/*
 * pages.h - Every web page of RailTkt is generated here by C code.
 * The router is handle_request(), declared in server.h.
 */
#ifndef PAGES_H
#define PAGES_H

#include "server.h"

/* style.c: writes the site's theme into a page */
void emit_style(StrBuf *b);

#endif /* PAGES_H */
