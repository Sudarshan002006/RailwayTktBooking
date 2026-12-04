/*
 * server.h - Minimal HTTP/1.1 server on raw sockets (Winsock / BSD sockets).
 */
#ifndef SERVER_H
#define SERVER_H

#include "model.h"
#include "util.h"

#define MAX_REQUEST_BYTES 32768

typedef struct {
    char method[8];
    char path[256];
    char query[2048];
    const char *body;       /* form body of POST requests ("" if none) */
    char sid[80];           /* session cookie value                   */
    int user;               /* logged-in user index, -1 if anonymous   */
    int https;              /* 1 when a proxy says the visitor used HTTPS */
} Request;

typedef struct {
    int status;
    StrBuf body;
    const char *ctype;      /* Content-Type, NULL = text/html          */
    int cache_secs;         /* > 0 lets the browser cache the response */
    char location[700];     /* set for redirects                       */
    char cookie[220];       /* Set-Cookie value, if any                */
    char disposition[160];  /* Content-Disposition, e.g. for the PDF   */
} Response;

/* Implemented in pages.c: fills the response for one request */
void handle_request(App *app, Request *req, Response *res);

/*
 * Runs until Ctrl+C. public_bind = 1 listens on all network interfaces
 * (needed in the cloud), 0 listens on this computer only.
 */
int server_run(App *app, int port, int public_bind);

#endif /* SERVER_H */
