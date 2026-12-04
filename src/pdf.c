/*
 * pdf.c - A tiny PDF writer and the e-ticket layout.
 *
 * A PDF is a list of numbered objects followed by a cross-reference table
 * giving each object's byte offset. We draw with the standard PDF
 * operators (re = rectangle, m/l = line, BT/Tj/ET = text) and use the
 * built-in Helvetica / Courier fonts, so no font files are needed.
 */
#include "pdf.h"
#include "rail.h"

#include <stdio.h>
#include <string.h>

#define PAGE_W 595.0
#define PAGE_H 842.0

enum { F_REG = 1, F_BOLD = 2, F_MONO = 3 };

/* Character widths (1/1000 em) of Helvetica and Helvetica-Bold, ASCII 32..126 */
static const short W_REG[95] = {
    278,278,355,556,556,889,667,191,333,333,389,584,278,333,278,278,556,556,556,556,
    556,556,556,556,556,556,278,278,584,584,584,556,1015,667,667,722,722,667,611,778,
    722,278,500,667,556,833,722,778,667,778,722,667,611,722,667,944,667,667,611,278,
    278,278,469,556,333,556,556,500,556,556,278,556,556,222,222,500,222,833,556,556,
    556,556,333,500,278,556,500,722,500,500,500,334,260,334,584
};
static const short W_BOLD[95] = {
    278,333,474,556,556,889,722,238,333,333,389,584,278,333,278,278,556,556,556,556,
    556,556,556,556,556,556,333,333,584,584,584,611,975,722,722,722,722,667,611,778,
    722,278,556,722,611,833,722,778,667,778,722,667,611,722,667,944,667,667,611,333,
    278,333,584,556,333,556,611,556,611,556,333,611,611,278,278,556,278,889,611,611,
    611,611,389,556,333,611,556,778,556,556,500,389,280,389,584
};

static double text_width(const char *s, int font, double size) {
    double w = 0;
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        int i = (c >= 32 && c <= 126) ? c - 32 : 0;
        w += font == F_MONO ? 600 : font == F_BOLD ? W_BOLD[i] : W_REG[i];
    }
    return w * size / 1000.0;
}

/* --- drawing primitives (write PDF operators into the content stream) --- */

static void color_fill(StrBuf *c, double r, double g, double b) {
    sb_printf(c, "%.3f %.3f %.3f rg\n", r, g, b);
}

static void color_stroke(StrBuf *c, double r, double g, double b) {
    sb_printf(c, "%.3f %.3f %.3f RG\n", r, g, b);
}

static void rect_fill(StrBuf *c, double x, double y, double w, double h) {
    sb_printf(c, "%.2f %.2f %.2f %.2f re f\n", x, y, w, h);
}

static void rect_stroke(StrBuf *c, double x, double y, double w, double h, double lw) {
    sb_printf(c, "%.2f w %.2f %.2f %.2f %.2f re S\n", lw, x, y, w, h);
}

static void line(StrBuf *c, double x1, double y1, double x2, double y2, double lw) {
    sb_printf(c, "%.2f w %.2f %.2f m %.2f %.2f l S\n", lw, x1, y1, x2, y2);
}

static void dashed_line(StrBuf *c, double x1, double y1, double x2, double y2) {
    sb_printf(c, "[4 3] 0 d 0.8 w %.2f %.2f m %.2f %.2f l S [] 0 d\n", x1, y1, x2, y2);
}

static void circle_fill(StrBuf *c, double cx, double cy, double r) {
    const double k = 0.5523 * r;   /* Bezier approximation of a circle */
    sb_printf(c, "%.2f %.2f m %.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c "
                 "%.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c f\n",
              cx + r, cy,
              cx + r, cy + k, cx + k, cy + r, cx, cy + r,
              cx - k, cy + r, cx - r, cy + k, cx - r, cy,
              cx - r, cy - k, cx - k, cy - r, cx, cy - r,
              cx + k, cy - r, cx + r, cy - k, cx + r, cy);
}

/* Text with PDF string escaping; align 0 = left, 1 = centre, 2 = right */
static void text(StrBuf *c, double x, double y, int font, double size, int align, const char *s) {
    const char *p;
    if (align == 1) x -= text_width(s, font, size) / 2;
    if (align == 2) x -= text_width(s, font, size);
    sb_printf(c, "BT /F%d %.1f Tf %.2f %.2f Td (", font, size, x, y);
    for (p = s; *p != '\0'; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '(' || ch == ')' || ch == '\\') {
            sb_putn(c, "\\", 1);
            sb_putn(c, p, 1);
        } else if (ch >= 32 && ch <= 126) {
            sb_putn(c, p, 1);
        } else {
            sb_putn(c, "?", 1);
        }
    }
    sb_puts(c, ") Tj ET\n");
}

static void label_value(StrBuf *c, double x, double y, const char *label, const char *value) {
    color_fill(c, 0.45, 0.49, 0.56);
    text(c, x, y, F_BOLD, 7, 0, label);
    color_fill(c, 0.07, 0.09, 0.15);
    text(c, x, y - 15, F_BOLD, 11, 0, value);
}

/* --- assemble objects + cross-reference table into a valid PDF file --- */

static void write_pdf(StrBuf *out, const StrBuf *content, const char *title) {
    size_t off[9];
    size_t xref;
    int i;
    char titled[160];

    snprintf(titled, sizeof(titled), "%s", title);
    sb_puts(out, "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
    off[1] = out->len;
    sb_puts(out, "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    off[2] = out->len;
    sb_puts(out, "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n");
    off[3] = out->len;
    sb_printf(out, "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.0f %.0f] "
                   "/Resources << /Font << /F1 5 0 R /F2 6 0 R /F3 7 0 R >> >> /Contents 4 0 R >>\nendobj\n",
              PAGE_W, PAGE_H);
    off[4] = out->len;
    sb_printf(out, "4 0 obj\n<< /Length %lu >>\nstream\n", (unsigned long)content->len);
    sb_putn(out, content->data, content->len);
    sb_puts(out, "\nendstream\nendobj\n");
    off[5] = out->len;
    sb_puts(out, "5 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>\nendobj\n");
    off[6] = out->len;
    sb_puts(out, "6 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>\nendobj\n");
    off[7] = out->len;
    sb_puts(out, "7 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Courier-Bold /Encoding /WinAnsiEncoding >>\nendobj\n");
    off[8] = out->len;
    sb_printf(out, "8 0 obj\n<< /Title (%s) /Producer (RailTkt PDF writer in C99) /Creator (RailTkt) >>\nendobj\n",
              titled);
    xref = out->len;
    sb_puts(out, "xref\n0 9\n0000000000 65535 f \n");
    for (i = 1; i <= 8; i++) {
        sb_printf(out, "%010lu 00000 n \n", (unsigned long)off[i]);
    }
    sb_printf(out, "trailer\n<< /Size 9 /Root 1 0 R /Info 8 0 R >>\nstartxref\n%lu\n%%%%EOF\n",
              (unsigned long)xref);
}

/* --- the ticket layout --- */

static const char *pax_status(const Booking *b, int st, int no, char *out, size_t n) {
    if (st == PAX_CNF) {
        char seat[40];
        seat_label(b->cls, no, seat, sizeof(seat));
        snprintf(out, n, "CNF %s", seat);
    } else if (st == PAX_WL) {
        snprintf(out, n, "WL %d", no);
    } else {
        snprintf(out, n, "CANCELLED");
    }
    return out;
}

void pdf_ticket(App *app, const Booking *b, const Train *t, StrBuf *out) {
    StrBuf c;
    char buf[160];
    char pretty[32];
    char arr_date[11];
    char arr_pretty[32];
    char booked[40];
    char now_s[40];
    double y;
    double route_size;
    int i;
    int refund = booking_refund_total(b);
    int total = b->fare_each * b->npax;
    int dmin = 0;
    int amin = 0;
    const double L = 40;
    const double R = PAGE_W - 40;

    (void)app;
    sb_init(&c, 8192);
    date_pretty(b->date, pretty, sizeof(pretty));
    time_parse_hhmm(t->dep, &dmin);
    time_parse_hhmm(t->arr, &amin);
    date_add_days(b->date, amin <= dmin ? 1 : 0, arr_date);
    date_pretty(arr_date, arr_pretty, sizeof(arr_pretty));
    format_timestamp(b->booked_at, booked, sizeof(booked));
    format_timestamp((long)time(NULL), now_s, sizeof(now_s));

    /* Header band */
    color_fill(&c, 0.184, 0.482, 0.965);
    rect_fill(&c, 0, PAGE_H - 118, PAGE_W, 118);
    color_fill(&c, 0.137, 0.408, 0.886);
    for (i = 0; i < 6; i++) {
        circle_fill(&c, PAGE_W - 60 - i * 26, PAGE_H - 30, 46 - i * 6);
    }
    color_fill(&c, 1, 1, 1);
    rect_fill(&c, L, PAGE_H - 62, 24, 24);
    color_fill(&c, 0.184, 0.482, 0.965);
    rect_fill(&c, L + 5, PAGE_H - 53, 14, 10);
    color_fill(&c, 1, 1, 1);
    text(&c, L + 34, PAGE_H - 57, F_BOLD, 20, 0, "RailTkt");
    text(&c, L, PAGE_H - 86, F_REG, 10, 0, "Electronic Reservation Slip (ERS)  -  Journey ticket");
    text(&c, R, PAGE_H - 46, F_BOLD, 8, 2, "PNR NUMBER");
    text(&c, R, PAGE_H - 72, F_MONO, 22, 2, b->pnr);
    snprintf(buf, sizeof(buf), "Booked on %s", booked);
    text(&c, R, PAGE_H - 92, F_REG, 8.5, 2, buf);

    /* Route */
    y = PAGE_H - 165;
    {
        /* station names share one line; shrink both if they would meet */
        double both = text_width(t->from, F_BOLD, 24) + text_width(t->to, F_BOLD, 24);
        route_size = both > 420 ? 24 * 420 / both : 24;
    }
    color_fill(&c, 0.07, 0.09, 0.15);
    text(&c, L, y, F_BOLD, route_size, 0, t->from);
    text(&c, R, y, F_BOLD, route_size, 2, t->to);
    color_fill(&c, 0.40, 0.44, 0.52);
    snprintf(buf, sizeof(buf), "Departs %s  -  %s", t->dep, pretty);
    text(&c, L, y - 20, F_REG, 10, 0, buf);
    snprintf(buf, sizeof(buf), "Arrives %s  -  %s", t->arr, arr_pretty);
    text(&c, R, y - 20, F_REG, 10, 2, buf);
    color_stroke(&c, 0.184, 0.482, 0.965);
    {
        double x1 = L + text_width(t->from, F_BOLD, route_size) + 16;
        double x2 = R - text_width(t->to, F_BOLD, route_size) - 16;
        if (x2 - x1 > 40) {
            dashed_line(&c, x1, y + 8, x2, y + 8);
            color_fill(&c, 0.184, 0.482, 0.965);
            circle_fill(&c, x1, y + 8, 3);
            circle_fill(&c, x2, y + 8, 3);
            snprintf(buf, sizeof(buf), "%d km", t->distance);
            color_fill(&c, 1, 1, 1);
            rect_fill(&c, (x1 + x2) / 2 - 28, y + 1, 56, 14);
            color_fill(&c, 0.184, 0.482, 0.965);
            text(&c, (x1 + x2) / 2, y + 4.5, F_BOLD, 8.5, 1, buf);
        }
    }

    /* Details grid */
    y -= 58;
    color_fill(&c, 0.965, 0.973, 0.984);
    rect_fill(&c, L, y - 30, R - L, 50);
    snprintf(buf, sizeof(buf), "%s  %s", t->number, t->name);
    if (text_width(buf, F_BOLD, 11) > 205) {
        snprintf(buf, sizeof(buf), "%s", t->number);   /* long names: number only */
    }
    label_value(&c, L + 14, y + 6, "TRAIN", buf);
    label_value(&c, L + 230, y + 6, "CLASS", class_label(b->cls));
    label_value(&c, L + 360, y + 6, "QUOTA", "General");
    snprintf(buf, sizeof(buf), "%d", b->npax);
    label_value(&c, L + 450, y + 6, "PASSENGERS", buf);

    /* Passenger table */
    y -= 62;
    color_fill(&c, 0.07, 0.09, 0.15);
    text(&c, L, y, F_BOLD, 12, 0, "Passenger details");
    y -= 22;
    color_fill(&c, 0.92, 0.94, 0.97);
    rect_fill(&c, L, y - 6, R - L, 20);
    color_fill(&c, 0.40, 0.44, 0.52);
    text(&c, L + 8, y, F_BOLD, 8, 0, "#");
    text(&c, L + 30, y, F_BOLD, 8, 0, "NAME");
    text(&c, L + 205, y, F_BOLD, 8, 0, "AGE");
    text(&c, L + 240, y, F_BOLD, 8, 0, "GENDER");
    text(&c, L + 300, y, F_BOLD, 8, 0, "BOOKING STATUS");
    text(&c, L + 420, y, F_BOLD, 8, 0, "CURRENT STATUS");
    for (i = 0; i < b->npax; i++) {
        const Passenger *p = &b->pax[i];
        char s1[48];
        char s2[48];
        y -= 24;
        color_fill(&c, 0.07, 0.09, 0.15);
        snprintf(buf, sizeof(buf), "%d", i + 1);
        text(&c, L + 8, y, F_REG, 10, 0, buf);
        {
            /* shrink long names so they never run into the Age column */
            double w = text_width(p->name, F_BOLD, 10);
            text(&c, L + 30, y, F_BOLD, w > 165 ? 10 * 165 / w : 10, 0, p->name);
        }
        snprintf(buf, sizeof(buf), "%d", p->age);
        text(&c, L + 205, y, F_REG, 10, 0, buf);
        text(&c, L + 240, y, F_REG, 10, 0, p->gender == 'M' ? "Male" : p->gender == 'F' ? "Female" : "Other");
        text(&c, L + 300, y, F_REG, 9.5, 0, pax_status(b, p->bk_status, p->bk_no, s1, sizeof(s1)));
        if (p->status == PAX_CNF) color_fill(&c, 0.09, 0.55, 0.30);
        else if (p->status == PAX_WL) color_fill(&c, 0.72, 0.43, 0.0);
        else color_fill(&c, 0.78, 0.16, 0.16);
        text(&c, L + 420, y, F_BOLD, 9.5, 0, pax_status(b, p->status, p->seat, s2, sizeof(s2)));
        color_stroke(&c, 0.90, 0.91, 0.93);
        line(&c, L, y - 9, R, y - 9, 0.6);
    }

    /* Fare box */
    y -= 50;
    color_stroke(&c, 0.85, 0.87, 0.91);
    rect_stroke(&c, L, y - 46, R - L, 64, 0.8);
    color_fill(&c, 0.40, 0.44, 0.52);
    text(&c, L + 14, y, F_BOLD, 7.5, 0, "FARE SUMMARY");
    color_fill(&c, 0.07, 0.09, 0.15);
    snprintf(buf, sizeof(buf), "Ticket fare: %d passenger(s) x Rs. %d", b->npax, b->fare_each);
    text(&c, L + 14, y - 18, F_REG, 10, 0, buf);
    snprintf(buf, sizeof(buf), "Rs. %d", total);
    text(&c, L + 300, y - 18, F_REG, 10, 0, buf);
    if (refund > 0) {
        text(&c, L + 14, y - 34, F_REG, 10, 0, "Refund for cancelled passengers");
        snprintf(buf, sizeof(buf), "- Rs. %d", refund);
        text(&c, L + 300, y - 34, F_REG, 10, 0, buf);
    }
    color_fill(&c, 0.40, 0.44, 0.52);
    text(&c, R - 14, y, F_BOLD, 7.5, 2, "TOTAL PAID");
    color_fill(&c, 0.184, 0.482, 0.965);
    snprintf(buf, sizeof(buf), "Rs. %d", total - refund);
    text(&c, R - 14, y - 32, F_BOLD, 22, 2, buf);

    /* Barcode generated from the PNR digits */
    y -= 110;
    {
        double x = L;
        const char *p;
        color_fill(&c, 0.07, 0.09, 0.15);
        for (p = b->pnr; *p != '\0'; p++) {
            int d = *p - '0';
            int k;
            for (k = 0; k < 4; k++) {
                double w = 1.0 + ((d + k * 3) % 3) * 0.9;
                rect_fill(&c, x, y, w, 44);
                x += w + 1.2 + ((d * (k + 1)) % 2) * 1.4;
            }
        }
        text(&c, L, y - 14, F_MONO, 10, 0, b->pnr);
    }
    color_fill(&c, 0.40, 0.44, 0.52);
    text(&c, R, y + 30, F_BOLD, 8, 2, booking_hours_left(app, b) > 4 ? "CHART NOT PREPARED" : "CHART PREPARED");
    text(&c, R, y + 16, F_REG, 8.5, 2, "Show this ticket with a valid photo ID.");

    /* Instructions */
    y -= 52;
    color_stroke(&c, 0.85, 0.87, 0.91);
    line(&c, L, y + 10, R, y + 10, 0.6);
    color_fill(&c, 0.07, 0.09, 0.15);
    text(&c, L, y - 6, F_BOLD, 10, 0, "Important");
    color_fill(&c, 0.35, 0.39, 0.46);
    text(&c, L, y - 22, F_REG, 8.5, 0, "- Waiting-list passengers move up automatically when confirmed passengers cancel.");
    text(&c, L, y - 35, F_REG, 8.5, 0, "- Cancellation refunds depend on the time left before departure (see the website).");
    text(&c, L, y - 48, F_REG, 8.5, 0, "- Please reach the station at least 30 minutes before departure.");

    /* Footer */
    color_fill(&c, 0.55, 0.58, 0.64);
    snprintf(buf, sizeof(buf), "Generated by RailTkt (written in C99) on %s.  College project demo - not valid for real travel.", now_s);
    text(&c, PAGE_W / 2, 30, F_REG, 7.5, 1, buf);

    snprintf(buf, sizeof(buf), "RailTkt ticket PNR %s", b->pnr);
    write_pdf(out, &c, buf);
    sb_free(&c);
}
