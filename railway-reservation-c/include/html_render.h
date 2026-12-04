#ifndef HTML_RENDER_H
#define HTML_RENDER_H

#include <stddef.h>
#include "railway.h"

/* Growable string buffer for safe, overflow-free HTML generation */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
    int error;
} HtmlBuf;

/* Buffer lifecycle and appending helpers */
int html_buf_init(HtmlBuf *buf, size_t initial_cap);
void html_buf_free(HtmlBuf *buf);
int html_buf_append_str(HtmlBuf *buf, const char *str);
int html_buf_append_fmt(HtmlBuf *buf, const char *fmt, ...);
int html_buf_append_escaped(HtmlBuf *buf, const char *raw_text);

/* Page renderers (pure basic HTML generated from C strings; no CSS or JS) */
int html_render_home(HtmlBuf *buf, const ReservationSystem *sys);
int html_render_book_page(HtmlBuf *buf,
                          const ReservationSystem *sys,
                          const char *message,
                          const Ticket *booked_ticket,
                          int is_error);
int html_render_cancel_page(HtmlBuf *buf,
                            const ReservationSystem *sys,
                            const char *message,
                            const Ticket *cancelled_ticket,
                            const Ticket *promoted_ticket,
                            int was_promoted,
                            int is_error);
int html_render_search_page(HtmlBuf *buf,
                            const char *query_pnr,
                            const Ticket *found_ticket,
                            int searched);
int html_render_confirmed_list(HtmlBuf *buf, const ReservationSystem *sys);
int html_render_waiting_list(HtmlBuf *buf, const ReservationSystem *sys);
int html_render_not_found(HtmlBuf *buf, const char *path);
int html_render_bad_request(HtmlBuf *buf, const char *reason);

#endif /* HTML_RENDER_H */
