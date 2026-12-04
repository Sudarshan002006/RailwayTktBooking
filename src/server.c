/*
 * server.c - HTTP/1.1 server written directly on sockets.
 * Works with Winsock on Windows and BSD sockets on Linux/macOS.
 * One request per connection, handled one at a time (no threads needed).
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L   /* socket, select and mkdir on Linux with -std=c99 */
#endif

#include "server.h"
#include "auth.h"

#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define close_sock closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define close_sock close
#endif

static volatile sig_atomic_t g_running = 1;

static void on_sigint(int sig) {
    (void)sig;
    g_running = 0;
}

static const char *status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 204: return "No Content";
        case 303: return "See Other";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        default:  return "Internal Server Error";
    }
}

static int send_all(sock_t s, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        size_t left = len - sent;
        int chunk = left > 65536 ? 65536 : (int)left;
        int n = (int)send(s, data + sent, chunk, 0);
        if (n <= 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static void send_response(sock_t s, Response *res) {
    StrBuf h;
    if (sb_init(&h, 512) != 0) {
        return;
    }
    sb_printf(&h, "HTTP/1.1 %d %s\r\n", res->status, status_text(res->status));
    sb_printf(&h, "Content-Type: %s\r\n", res->ctype ? res->ctype : "text/html; charset=UTF-8");
    sb_printf(&h, "Content-Length: %lu\r\n", (unsigned long)res->body.len);
    if (res->cache_secs > 0) {
        sb_printf(&h, "Cache-Control: public, max-age=%d\r\n", res->cache_secs);
    } else {
        sb_puts(&h, "Cache-Control: no-store\r\n");
    }
    if (res->disposition[0] != '\0') {
        sb_printf(&h, "Content-Disposition: %s\r\n", res->disposition);
    }
    sb_puts(&h, "X-Content-Type-Options: nosniff\r\n"
                "X-Frame-Options: DENY\r\n"
                "Referrer-Policy: same-origin\r\n"
                "Content-Security-Policy: default-src 'none'; style-src 'self' 'unsafe-inline'; "
                "img-src 'self' data:; form-action 'self'; base-uri 'none'; frame-ancestors 'none'\r\n"
                "Connection: close\r\n");
    if (res->location[0] != '\0') {
        sb_printf(&h, "Location: %s\r\n", res->location);
    }
    if (res->cookie[0] != '\0') {
        sb_printf(&h, "Set-Cookie: %s\r\n", res->cookie);
    }
    sb_puts(&h, "\r\n");
    if (!h.error && send_all(s, h.data, h.len) == 0 && res->body.len > 0) {
        send_all(s, res->body.data, res->body.len);
    }
    sb_free(&h);
}

/* Case-insensitive search for a header; copies its value into out */
static int header_value(const char *head, size_t head_len, const char *name,
                        char *out, size_t n) {
    size_t nl = strlen(name);
    const char *p = head;
    const char *end = head + head_len;

    out[0] = '\0';
    while (p < end) {
        const char *eol = p;
        while (eol < end && *eol != '\n') {
            eol++;
        }
        if ((size_t)(eol - p) > nl && p[nl] == ':') {
            size_t i;
            int match = 1;
            for (i = 0; i < nl; i++) {
                if (tolower((unsigned char)p[i]) != tolower((unsigned char)name[i])) {
                    match = 0;
                    break;
                }
            }
            if (match) {
                const char *v = p + nl + 1;
                size_t len;
                while (v < eol && (*v == ' ' || *v == '\t')) {
                    v++;
                }
                len = (size_t)(eol - v);
                while (len > 0 && (v[len - 1] == '\r' || v[len - 1] == ' ')) {
                    len--;
                }
                if (len >= n) {
                    len = n - 1;
                }
                memcpy(out, v, len);
                out[len] = '\0';
                return 1;
            }
        }
        p = eol + 1;
    }
    return 0;
}

/* Pull "sid=..." out of a Cookie header */
static void cookie_sid(const char *cookies, char *out, size_t n) {
    const char *p = cookies;
    out[0] = '\0';
    while (p != NULL && *p != '\0') {
        while (*p == ' ' || *p == ';') {
            p++;
        }
        if (strncmp(p, "sid=", 4) == 0) {
            size_t len = strcspn(p + 4, "; ");
            if (len >= n) {
                len = n - 1;
            }
            memcpy(out, p + 4, len);
            out[len] = '\0';
            return;
        }
        p = strchr(p, ';');
    }
}

/* Read headers and (Content-Length) body. Returns header length, -1 bad, -2 too big */
static int read_request(sock_t s, char *buf, size_t cap, size_t *total_out) {
    size_t total = 0;
    long need = -1;
    int head_len = -1;

    while (total + 1 < cap) {
        int n = (int)recv(s, buf + total, (int)(cap - 1 - total), 0);
        if (n <= 0) {
            break;
        }
        total += (size_t)n;
        buf[total] = '\0';
        if (head_len < 0) {
            char *e = strstr(buf, "\r\n\r\n");
            if (e != NULL) {
                char cl[32];
                long body_len = 0;
                head_len = (int)(e - buf) + 4;
                if (header_value(buf, (size_t)head_len, "Content-Length", cl, sizeof(cl))) {
                    body_len = strtol(cl, NULL, 10);
                    if (body_len < 0) {
                        return -1;
                    }
                }
                need = head_len + body_len;
                if ((size_t)need >= cap) {
                    return -2;
                }
            }
        }
        if (need >= 0 && (long)total >= need) {
            break;
        }
    }
    if (head_len < 0) {
        return -1;
    }
    *total_out = total;
    return head_len;
}

static void handle_connection(App *app, sock_t s) {
    static char buf[MAX_REQUEST_BYTES];
    size_t total = 0;
    int head_len;
    char target[2400];
    char cookies[1024];
    Request req;
    Response res;
    char *q;

    memset(&req, 0, sizeof(req));
    memset(&res, 0, sizeof(res));
    req.user = -1;
    res.status = 200;
    if (sb_init(&res.body, 16384) != 0) {
        return;
    }

    head_len = read_request(s, buf, sizeof(buf), &total);
    if (head_len < 0 || sscanf(buf, "%7s %2399s", req.method, target) != 2) {
        res.status = head_len == -2 ? 413 : 400;
        sb_puts(&res.body, "<h1>Bad request</h1>");
        send_response(s, &res);
        sb_free(&res.body);
        return;
    }

    q = strchr(target, '?');
    if (q != NULL) {
        *q = '\0';
        str_copy(req.query, sizeof(req.query), q + 1);
    }
    str_copy(req.path, sizeof(req.path), target);
    req.body = buf + head_len;

    if (header_value(buf, (size_t)head_len, "Cookie", cookies, sizeof(cookies))) {
        cookie_sid(cookies, req.sid, sizeof(req.sid));
        req.user = auth_session_user(app, req.sid);
    }
    {
        char proto[16];
        if (header_value(buf, (size_t)head_len, "X-Forwarded-Proto", proto, sizeof(proto))) {
            req.https = strcmp(proto, "https") == 0;
        }
    }

    handle_request(app, &req, &res);
    if (res.body.error) {
        sb_free(&res.body);
        sb_init(&res.body, 64);
        res.status = 500;
        sb_puts(&res.body, "<h1>Server ran out of memory</h1>");
    }
    send_response(s, &res);
    sb_free(&res.body);
}

#define WAIT_SLOTS 48
static struct {
    sock_t s;
    time_t since;
} g_wait[WAIT_SLOTS];
static int g_nwait = 0;

static void set_timeouts(sock_t s, int seconds) {
#ifdef _WIN32
    DWORD ms = (DWORD)seconds * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof(ms));
#else
    struct timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

int server_run(App *app, int port, int public_bind) {
    sock_t srv;
    struct sockaddr_in addr;
    int yes = 1;
    int i0;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "Could not start Winsock.\n");
        return -1;
    }
#endif
    signal(SIGINT, on_sigint);
    signal(SIGTERM, on_sigint);     /* cloud hosts stop containers with SIGTERM */
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);       /* a closed browser tab must not kill us */
#endif

    srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv == BAD_SOCK) {
        fprintf(stderr, "Could not create a socket.\n");
        return -1;
    }
#ifndef _WIN32
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof(yes));
#else
    (void)yes;
#endif
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(public_bind ? INADDR_ANY : INADDR_LOOPBACK);
    addr.sin_port = htons((unsigned short)port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 32) != 0) {
        fprintf(stderr, "Port %d is busy. Close the other program or pass another port.\n", port);
        close_sock(srv);
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    if (public_bind) {
        printf("\n  %s is listening on port %d (all network interfaces)\n", APP_NAME, port);
    } else {
        printf("\n  %s is running  ->  open http://localhost:%d in your browser\n", APP_NAME, port);
    }
    printf("  Press Ctrl+C to stop.\n\n");
    fflush(stdout);

    /*
     * Browsers open spare connections in advance and may send nothing on them
     * for a while. Accepted sockets therefore wait in a small list and are
     * served only once their request has arrived, so one idle connection can
     * never hold up the pictures and pages asked for on the others.
     */
    while (g_running) {
        fd_set set;
        struct timeval tv;
        sock_t top = srv;
        time_t now;
        int i;

        FD_ZERO(&set);
        FD_SET(srv, &set);
        for (i = 0; i < g_nwait; i++) {
            FD_SET(g_wait[i].s, &set);
            if (g_wait[i].s > top) {
                top = g_wait[i].s;
            }
        }
        tv.tv_sec = 1;              /* wake up every second to check Ctrl+C */
        tv.tv_usec = 0;
        if (select((int)top + 1, &set, NULL, NULL, &tv) > 0) {
            if (FD_ISSET(srv, &set)) {
                sock_t cli = accept(srv, NULL, NULL);
                if (cli != BAD_SOCK) {
                    set_timeouts(cli, 5);
                    if (g_nwait == WAIT_SLOTS) {        /* list full: drop the oldest idle one */
                        close_sock(g_wait[0].s);
                        memmove(&g_wait[0], &g_wait[1], sizeof(g_wait[0]) * (WAIT_SLOTS - 1));
                        g_nwait--;
                    }
                    g_wait[g_nwait].s = cli;
                    g_wait[g_nwait].since = time(NULL);
                    g_nwait++;
                }
            }
            for (i = 0; i < g_nwait; i++) {
                if (FD_ISSET(g_wait[i].s, &set)) {
                    sock_t cli = g_wait[i].s;
                    g_wait[i] = g_wait[--g_nwait];
                    FD_CLR(cli, &set);
                    handle_connection(app, cli);
                    close_sock(cli);
                    i--;
                }
            }
        }
        now = time(NULL);
        for (i = 0; i < g_nwait; i++) {
            if (now - g_wait[i].since > 15) {           /* silent for too long: let it go */
                close_sock(g_wait[i].s);
                g_wait[i--] = g_wait[--g_nwait];
            }
        }
    }
    for (i0 = 0; i0 < g_nwait; i0++) {
        close_sock(g_wait[i0].s);
    }

    printf("\nStopping server...\n");
    close_sock(srv);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
