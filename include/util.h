/*
 * util.h - String buffer, text, form and date helpers (pure C99).
 */
#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <time.h>

#if defined(__GNUC__)
#define PRINTF_LIKE(a, b) __attribute__((format(printf, a, b)))
#else
#define PRINTF_LIKE(a, b)
#endif

/* Growable string buffer used to build every web page */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
    int error;
} StrBuf;

int  sb_init(StrBuf *b, size_t cap);
void sb_free(StrBuf *b);
void sb_putn(StrBuf *b, const char *s, size_t n);
void sb_puts(StrBuf *b, const char *s);
void sb_printf(StrBuf *b, const char *fmt, ...) PRINTF_LIKE(2, 3);
void sb_esc(StrBuf *b, const char *s);   /* HTML-escaped text      */
void sb_url(StrBuf *b, const char *s);   /* URL-encoded parameter  */

/* Strings */
void str_copy(char *dst, size_t n, const char *src);
int  str_ieq(const char *a, const char *b);
void str_trim(char *s);
void str_lower(char *s);
int  str_has_ctrl(const char *s);
int  parse_int(const char *s, int lo, int hi, int *out);

/* application/x-www-form-urlencoded */
int form_get(const char *src, const char *key, char *out, size_t n);

/* Dates are "YYYY-MM-DD", times are "HH:MM" (local time) */
int    date_parse(const char *s, struct tm *out);
void   date_today(char *out);                       /* out >= 11 bytes */
void   date_add_days(const char *in, int days, char *out);
int    date_diff_days(const char *from, const char *to);
int    date_weekday(const char *s);                 /* 0 = Mon .. 6 = Sun */
void   date_pretty(const char *s, char *out, size_t n);
int    time_parse_hhmm(const char *s, int *minutes);
double hours_until(const char *date, const char *hhmm);
void   format_timestamp(long t, char *out, size_t n);

#endif /* UTIL_H */
