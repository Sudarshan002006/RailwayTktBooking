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
} Request;

typedef struct {
    int status;
    StrBuf body;
    char location[700];     /* set for redirects        */
    char cookie[200];       /* Set-Cookie value, if any */
} Response;

/* Implemented in pages.c: fills the response for one request */
void handle_request(App *app, Request *req, Response *res);

/* Runs until Ctrl+C. Returns 0 on clean exit, -1 if the port can't be opened. */
int server_run(App *app, int port);

#endif /* SERVER_H */
