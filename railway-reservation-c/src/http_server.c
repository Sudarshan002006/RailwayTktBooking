#include "http_server.h"
#include "html_render.h"
#include "storage.h"

#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <winsock2.h>
    #include <ws2tcpip.h>
    typedef SOCKET sock_t;
    #define INVALID_SOCK INVALID_SOCKET
    #define close_sock(s) closesocket(s)
#else
    #include <arpa/inet.h>
    #include <errno.h>
    #include <netinet/in.h>
    #include <sys/socket.h>
    #include <sys/time.h>
    #include <unistd.h>
    typedef int sock_t;
    #define INVALID_SOCK (-1)
    #define close_sock(s) close(s)
#endif

/* Graceful shutdown flag toggled by Ctrl+C (SIGINT) */
static volatile sig_atomic_t g_keep_running = 1;

static void handle_sigint(int sig) {
    (void)sig;
    g_keep_running = 0;
}

static int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode URL-encoded form data ('+' -> space, '%XX' -> byte) safely */
void http_url_decode(const char *src, char *dst, size_t dst_size) {
    size_t di = 0;

    if (dst == NULL || dst_size == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    while (*src != '\0' && di + 1 < dst_size) {
        if (*src == '+') {
            dst[di++] = ' ';
            src++;
        } else if (*src == '%' && src[1] != '\0' && src[2] != '\0') {
            int hi = hex_value(src[1]);
            int lo = hex_value(src[2]);
            if (hi >= 0 && lo >= 0) {
                unsigned char decoded = (unsigned char)((hi << 4) | lo);
                /* Ignore embedded null bytes to prevent string truncation tricks */
                if (decoded != '\0') {
                    dst[di++] = (char)decoded;
                }
                src += 3;
            } else {
                dst[di++] = *src++;
            }
        } else {
            dst[di++] = *src++;
        }
    }
    dst[di] = '\0';
}

/* Extract and URL-decode key=value from a query string or POST body */
int http_get_form_field(const char *body,
                        const char *key,
                        char *out_val,
                        size_t out_size) {
    size_t key_len;
    const char *p;

    if (out_val != NULL && out_size > 0) {
        out_val[0] = '\0';
    }
    if (body == NULL || key == NULL || out_val == NULL || out_size == 0) {
        return 0;
    }

    key_len = strlen(key);
    p = body;

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t pair_len = (amp != NULL) ? (size_t)(amp - p) : strlen(p);

        if (pair_len > key_len &&
            strncmp(p, key, key_len) == 0 &&
            p[key_len] == '=') {
            char encoded[512];
            size_t val_len = pair_len - key_len - 1;
            if (val_len >= sizeof(encoded)) {
                val_len = sizeof(encoded) - 1;
            }
            memcpy(encoded, p + key_len + 1, val_len);
            encoded[val_len] = '\0';
            http_url_decode(encoded, out_val, out_size);
            return 1;
        }

        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return 0;
}

/* Case-insensitive header lookup for Content-Length */
static int parse_content_length(const char *headers, size_t headers_len) {
    size_t i = 0;
    const char *target = "content-length:";
    size_t target_len = strlen(target);

    while (i < headers_len) {
        size_t line_start = i;
        size_t line_end;
        size_t j;
        int match = 1;

        while (i < headers_len && headers[i] != '\n') {
            i++;
        }
        line_end = i;
        if (i < headers_len && headers[i] == '\n') {
            i++;
        }

        if (line_end - line_start < target_len) {
            continue;
        }

        for (j = 0; j < target_len; j++) {
            if (tolower((unsigned char)headers[line_start + j]) != target[j]) {
                match = 0;
                break;
            }
        }

        if (match) {
            const char *val_str = headers + line_start + target_len;
            while (val_str < headers + line_end && (*val_str == ' ' || *val_str == '\t')) {
                val_str++;
            }
            return atoi(val_str);
        }
    }
    return 0;
}

/* Parse strict integer age from form input */
static int parse_age_field(const char *str, int *age_out) {
    char *endptr = NULL;
    long val;
    const char *p = str;

    if (str == NULL || age_out == NULL) {
        return 0;
    }
    while (*p != '\0' && isspace((unsigned char)*p)) {
        p++;
    }
    if (*p == '\0') {
        return 0;
    }
    val = strtol(p, &endptr, 10);
    while (endptr != NULL && *endptr != '\0' && isspace((unsigned char)*endptr)) {
        endptr++;
    }
    if (endptr == p || *endptr != '\0' || val < 1 || val > 120) {
        return 0;
    }
    *age_out = (int)val;
    return 1;
}

/* Send all bytes over a socket, handling partial writes safely */
static int send_all(sock_t client, const char *data, size_t len) {
    size_t sent_total = 0;

    while (sent_total < len) {
        size_t remaining = len - sent_total;
#ifdef _WIN32
        int chunk = (remaining > 32768) ? 32768 : (int)remaining;
        int n = send(client, data + sent_total, chunk, 0);
#else
        ssize_t n = send(client, data + sent_total, remaining, 0);
#endif
        if (n <= 0) {
            return -1;
        }
        sent_total += (size_t)n;
    }
    return 0;
}

static void send_html_response(sock_t client,
                               int status_code,
                               const char *status_text,
                               const HtmlBuf *body) {
    char header[512];
    int header_len;

    if (body == NULL || body->data == NULL) {
        return;
    }

    header_len = snprintf(
        header,
        sizeof(header),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: text/html; charset=UTF-8\r\n"
        "Content-Length: %lu\r\n"
        "Connection: close\r\n"
        "\r\n",
        status_code,
        status_text,
        (unsigned long)body->len
    );

    if (header_len > 0 && (size_t)header_len < sizeof(header)) {
        if (send_all(client, header, (size_t)header_len) == 0) {
            send_all(client, body->data, body->len);
        }
    }
}

/* Read full HTTP headers plus optional Content-Length body up to max buffer size */
static int read_http_request(sock_t client, char *buf, size_t buf_size, size_t *out_len) {
    size_t total = 0;
    char *header_end = NULL;
    int content_length = 0;
    size_t header_bytes = 0;

    while (total + 1 < buf_size) {
#ifdef _WIN32
        int space = (int)(buf_size - 1 - total);
        int n = recv(client, buf + total, space, 0);
#else
        ssize_t n = recv(client, buf + total, buf_size - 1 - total, 0);
#endif
        if (n <= 0) {
            break;
        }
        total += (size_t)n;
        buf[total] = '\0';

        if (header_end == NULL) {
            header_end = strstr(buf, "\r\n\r\n");
            if (header_end != NULL) {
                header_bytes = (size_t)((header_end - buf) + 4);
                content_length = parse_content_length(buf, header_bytes);
                if (content_length < 0) {
                    content_length = 0;
                }
                if (header_bytes + (size_t)content_length >= buf_size) {
                    return -1; /* Request too large */
                }
            }
        }

        if (header_end != NULL && total >= header_bytes + (size_t)content_length) {
            break;
        }
    }

    if (total == 0 || header_end == NULL) {
        return -1;
    }

    *out_len = total;
    return 0;
}

static void handle_client_request(sock_t client,
                                  ReservationSystem *sys,
                                  const char *data_file) {
    char req[MAX_HTTP_REQUEST_SIZE];
    size_t req_len = 0;
    char method[16];
    char target[512];
    char path[256];
    const char *query = "";
    const char *body = "";
    char *qmark;
    char *header_end;
    HtmlBuf html;
    int status_code = 200;
    const char *status_text = "OK";

    if (html_buf_init(&html, 4096) != 0) {
        return;
    }

    if (read_http_request(client, req, sizeof(req), &req_len) != 0) {
        status_code = 400;
        status_text = "Bad Request";
        html_render_bad_request(&html, "Incomplete or oversized HTTP request.");
        send_html_response(client, status_code, status_text, &html);
        html_buf_free(&html);
        return;
    }

    if (sscanf(req, "%15s %511s", method, target) != 2) {
        status_code = 400;
        status_text = "Bad Request";
        html_render_bad_request(&html, "Malformed HTTP request line.");
        send_html_response(client, status_code, status_text, &html);
        html_buf_free(&html);
        return;
    }

    /* Separate path and query string */
    qmark = strchr(target, '?');
    if (qmark != NULL) {
        size_t plen = (size_t)(qmark - target);
        if (plen >= sizeof(path)) {
            plen = sizeof(path) - 1;
        }
        memcpy(path, target, plen);
        path[plen] = '\0';
        query = qmark + 1;
    } else {
        size_t plen = strlen(target);
        if (plen >= sizeof(path)) {
            plen = sizeof(path) - 1;
        }
        memcpy(path, target, plen);
        path[plen] = '\0';
    }

    header_end = strstr(req, "\r\n\r\n");
    if (header_end != NULL) {
        body = header_end + 4;
    }

    /* Route dispatch across the 6 web pages */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/") == 0) {
        html_render_home(&html, sys);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/book") == 0) {
        html_render_book_page(&html, sys, NULL, NULL, 0);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/book") == 0) {
        char name_val[128];
        char age_str[32];
        char gender_val[32];
        char err_msg[160];
        int age = 0;
        Ticket booked;
        BookResult res;

        int has_name = http_get_form_field(body, "name", name_val, sizeof(name_val));
        int has_age = http_get_form_field(body, "age", age_str, sizeof(age_str));
        int has_gender = http_get_form_field(body, "gender", gender_val, sizeof(gender_val));

        if (!has_name || !has_age || !has_gender || !parse_age_field(age_str, &age)) {
            status_code = 400;
            status_text = "Bad Request";
            html_render_book_page(
                &html,
                sys,
                "Please enter a valid name, numeric age (1-120), and gender.",
                NULL,
                1
            );
        } else {
            res = railway_book_ticket(sys, name_val, age, gender_val, &booked, err_msg, sizeof(err_msg));
            if (res == BOOK_CONFIRMED) {
                storage_save(sys, data_file);
                html_render_book_page(&html, sys, "Ticket confirmed and seat assigned.", &booked, 0);
            } else if (res == BOOK_WAITING) {
                storage_save(sys, data_file);
                html_render_book_page(
                    &html,
                    sys,
                    "All 10 confirmed seats are full. Passenger added to the waiting queue.",
                    &booked,
                    0
                );
            } else if (res == BOOK_FULL) {
                status_code = 409;
                status_text = "Conflict";
                html_render_book_page(&html, sys, err_msg, NULL, 1);
            } else {
                status_code = 400;
                status_text = "Bad Request";
                html_render_book_page(&html, sys, err_msg, NULL, 1);
            }
        }
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/cancel") == 0) {
        html_render_cancel_page(&html, sys, NULL, NULL, NULL, 0, 0);
    } else if (strcmp(method, "POST") == 0 && strcmp(path, "/cancel") == 0) {
        char pnr_val[32];
        Ticket cancelled;
        Ticket promoted;
        int was_promoted = 0;
        CancelResult res;

        if (!http_get_form_field(body, "pnr", pnr_val, sizeof(pnr_val))) {
            status_code = 400;
            status_text = "Bad Request";
            html_render_cancel_page(&html, sys, "Please provide a PNR number.", NULL, NULL, 0, 1);
        } else {
            res = railway_cancel_ticket(sys, pnr_val, &cancelled, &promoted, &was_promoted);
            if (res == CANCEL_CONFIRMED_OK) {
                storage_save(sys, data_file);
                if (was_promoted) {
                    html_render_cancel_page(
                        &html,
                        sys,
                        "Confirmed ticket cancelled. First waiting passenger promoted to the freed seat.",
                        &cancelled,
                        &promoted,
                        1,
                        0
                    );
                } else {
                    html_render_cancel_page(
                        &html,
                        sys,
                        "Confirmed ticket cancelled and seat is now available.",
                        &cancelled,
                        NULL,
                        0,
                        0
                    );
                }
            } else if (res == CANCEL_WAITING_OK) {
                storage_save(sys, data_file);
                html_render_cancel_page(
                    &html,
                    sys,
                    "Waiting list ticket cancelled and remaining queue positions updated.",
                    &cancelled,
                    NULL,
                    0,
                    0
                );
            } else if (res == CANCEL_INVALID_PNR) {
                status_code = 400;
                status_text = "Bad Request";
                html_render_cancel_page(
                    &html,
                    sys,
                    "Invalid PNR format. Use PNR followed by digits (for example, PNR1001).",
                    NULL,
                    NULL,
                    0,
                    1
                );
            } else {
                status_code = 404;
                status_text = "Not Found";
                html_render_cancel_page(
                    &html,
                    sys,
                    "PNR not found in confirmed or waiting lists.",
                    NULL,
                    NULL,
                    0,
                    1
                );
            }
        }
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/search") == 0) {
        char pnr_val[32];
        if (http_get_form_field(query, "pnr", pnr_val, sizeof(pnr_val)) && pnr_val[0] != '\0') {
            const Ticket *found = railway_find_by_pnr(sys, pnr_val);
            html_render_search_page(&html, pnr_val, found, 1);
        } else {
            html_render_search_page(&html, "", NULL, 0);
        }
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/confirmed") == 0) {
        html_render_confirmed_list(&html, sys);
    } else if (strcmp(method, "GET") == 0 && strcmp(path, "/waiting") == 0) {
        html_render_waiting_list(&html, sys);
    } else {
        status_code = 404;
        status_text = "Not Found";
        html_render_not_found(&html, path);
    }

    send_html_response(client, status_code, status_text, &html);
    html_buf_free(&html);
}

static void set_socket_timeout(sock_t sock, int seconds) {
#ifdef _WIN32
    DWORD timeout_ms = (DWORD)(seconds * 1000);
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout_ms, (int)sizeof(timeout_ms));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&timeout_ms, (int)sizeof(timeout_ms));
#else
    struct timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

int http_server_run(ReservationSystem *sys, const char *data_file, int port) {
    sock_t server_fd;
    struct sockaddr_in addr;
    int opt = 1;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed.\n");
        return -1;
    }
#endif

    signal(SIGINT, handle_sigint);
    g_keep_running = 1;

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == INVALID_SOCK) {
        fprintf(stderr, "Failed to create server socket.\n");
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
    /* 1-second accept timeout lets Ctrl+C shut down cleanly on both Windows and Linux */
    set_socket_timeout(server_fd, 1);

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "Failed to bind port %d. Is another server already running?\n", port);
        close_sock(server_fd);
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    if (listen(server_fd, 16) != 0) {
        fprintf(stderr, "Failed to listen on port %d.\n", port);
        close_sock(server_fd);
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }

    printf("Server listening on http://localhost:%d (Press Ctrl+C to stop)\n", port);
    fflush(stdout);

    while (g_keep_running) {
        struct sockaddr_in client_addr;
#ifdef _WIN32
        int client_len = (int)sizeof(client_addr);
#else
        socklen_t client_len = (socklen_t)sizeof(client_addr);
#endif
        sock_t client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd == INVALID_SOCK) {
            continue; /* Timeout or interrupted by SIGINT: re-check g_keep_running */
        }

        set_socket_timeout(client_fd, 5);
        handle_client_request(client_fd, sys, data_file);
        close_sock(client_fd);
    }

    printf("\nShutting down server cleanly...\n");
    close_sock(server_fd);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
