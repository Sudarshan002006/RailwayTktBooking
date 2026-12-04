/*
 * pdf.h - Writes the e-ticket as a real PDF file (PDF 1.4), from scratch in C.
 */
#ifndef PDF_H
#define PDF_H

#include "model.h"
#include "util.h"

/* Appends a complete one-page A4 PDF ticket for booking b to out */
void pdf_ticket(App *app, const Booking *b, const Train *t, StrBuf *out);

#endif /* PDF_H */
