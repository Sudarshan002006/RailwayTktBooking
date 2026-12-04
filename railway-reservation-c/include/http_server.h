#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include <stddef.h>
#include "railway.h"

#ifndef SERVER_PORT
#define SERVER_PORT 8080
#endif
#define MAX_HTTP_REQUEST_SIZE 16384

/*
 * Decodes an application/x-www-form-urlencoded string:
 * '+' becomes space, '%XX' becomes the corresponding byte.
 * Rejects embedded null bytes and safely null-terminates dst.
 */
void http_url_decode(const char *src, char *dst, size_t dst_size);

/*
 * Extracts and URL-decodes a field from a query string or POST form body
 * (e.g., "name=Aarav+Sharma&age=24&gender=M").
 * Returns 1 if the key was found, 0 otherwise.
 */
int http_get_form_field(const char *body,
                        const char *key,
                        char *out_val,
                        size_t out_size);

/*
 * Starts the cross-platform HTTP/1.1 server on the given port (8080).
 * Loops until stopped via Ctrl+C (SIGINT), persisting changes to data_file.
 * Returns 0 on clean shutdown, -1 on startup error.
 */
int http_server_run(ReservationSystem *sys, const char *data_file, int port);

#endif /* HTTP_SERVER_H */
