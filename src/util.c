/*
 * util.c - String buffer, text, form and date helpers (pure C99).
 */
#include "util.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* StrBuf                                                              */
/* ------------------------------------------------------------------ */

static int sb_reserve(StrBuf *b, size_t extra) {
    size_t need;
    size_t cap;
    char *p;

    if (b->error) {
        return -1;
    }
    need = b->len + extra + 1;
    if (need <= b->cap) {
        return 0;
    }
    cap = b->cap ? b->cap : 1024;
    while (cap < need) {
        cap *= 2;
    }
    p = (char *)realloc(b->data, cap);
    if (p == NULL) {
        b->error = 1;
        return -1;
    }
    b->data = p;
    b->cap = cap;
    return 0;
}

int sb_init(StrBuf *b, size_t cap) {
    if (cap < 64) {
        cap = 64;
    }
    b->data = (char *)malloc(cap);
    b->len = 0;
    b->cap = b->data ? cap : 0;
    b->error = b->data ? 0 : 1;
    if (b->data) {
        b->data[0] = '\0';
    }
    return b->error ? -1 : 0;
}

void sb_free(StrBuf *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void sb_putn(StrBuf *b, const char *s, size_t n) {
    if (s == NULL || sb_reserve(b, n) != 0) {
        return;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void sb_puts(StrBuf *b, const char *s) {
    if (s != NULL) {
        sb_putn(b, s, strlen(s));
    }
}

void sb_printf(StrBuf *b, const char *fmt, ...) {
    va_list ap;
    va_list ap2;
    int n;

    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(NULL, 0, fmt, ap2);
    va_end(ap2);
    if (n < 0 || sb_reserve(b, (size_t)n) != 0) {
        va_end(ap);
        return;
    }
    vsnprintf(b->data + b->len, (size_t)n + 1, fmt, ap);
    b->len += (size_t)n;
    va_end(ap);
}

/* Escape characters that have meaning in HTML so user text is shown, never run */
void sb_esc(StrBuf *b, const char *s) {
    for (; s != NULL && *s != '\0'; s++) {
        switch (*s) {
            case '&':  sb_puts(b, "&amp;");  break;
            case '<':  sb_puts(b, "&lt;");   break;
            case '>':  sb_puts(b, "&gt;");   break;
            case '"':  sb_puts(b, "&quot;"); break;
            case '\'': sb_puts(b, "&#39;");  break;
            default:   sb_putn(b, s, 1);     break;
        }
    }
}

void sb_url(StrBuf *b, const char *s) {
    static const char hex[] = "0123456789ABCDEF";
    for (; s != NULL && *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            sb_putn(b, s, 1);
        } else if (c == ' ') {
            sb_puts(b, "+");
        } else {
            char t[3];
            t[0] = '%';
            t[1] = hex[c >> 4];
            t[2] = hex[c & 15];
            sb_putn(b, t, 3);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Strings                                                             */
/* ------------------------------------------------------------------ */

void str_copy(char *dst, size_t n, const char *src) {
    size_t i = 0;
    if (dst == NULL || n == 0) {
        return;
    }
    if (src != NULL) {
        while (i + 1 < n && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

int str_ieq(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

void str_trim(char *s) {
    size_t len;
    size_t start = 0;

    if (s == NULL) {
        return;
    }
    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    while (s[start] != '\0' && isspace((unsigned char)s[start])) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);
    }
}

void str_lower(char *s) {
    for (; s != NULL && *s != '\0'; s++) {
        *s = (char)tolower((unsigned char)*s);
    }
}

int str_has_ctrl(const char *s) {
    for (; s != NULL && *s != '\0'; s++) {
        if ((unsigned char)*s < 32 || *s == 127) {
            return 1;
        }
    }
    return 0;
}

/* Strict integer parse within [lo, hi]; surrounding spaces allowed */
int parse_int(const char *s, int lo, int hi, int *out) {
    char *end = NULL;
    long v;

    if (s == NULL) {
        return 0;
    }
    while (isspace((unsigned char)*s)) {
        s++;
    }
    if (*s == '\0') {
        return 0;
    }
    v = strtol(s, &end, 10);
    while (end != NULL && isspace((unsigned char)*end)) {
        end++;
    }
    if (end == s || end == NULL || *end != '\0' || v < lo || v > hi) {
        return 0;
    }
    if (out != NULL) {
        *out = (int)v;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Form decoding                                                       */
/* ------------------------------------------------------------------ */

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode_n(const char *src, size_t srclen, char *dst, size_t n) {
    size_t i = 0;
    size_t o = 0;

    while (i < srclen && o + 1 < n) {
        char c = src[i];
        if (c == '+') {
            dst[o++] = ' ';
            i++;
        } else if (c == '%' && i + 2 < srclen &&
                   hex_val(src[i + 1]) >= 0 && hex_val(src[i + 2]) >= 0) {
            char d = (char)((hex_val(src[i + 1]) << 4) | hex_val(src[i + 2]));
            if (d != '\0') {
                dst[o++] = d;
            }
            i += 3;
        } else {
            dst[o++] = c;
            i++;
        }
    }
    dst[o] = '\0';
}

/* Find key=value in "a=1&b=2" style text, URL-decode the value into out */
int form_get(const char *src, const char *key, char *out, size_t n) {
    size_t klen;
    const char *p = src;

    if (out != NULL && n > 0) {
        out[0] = '\0';
    }
    if (src == NULL || key == NULL || out == NULL || n == 0) {
        return 0;
    }
    klen = strlen(key);
    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t plen = amp ? (size_t)(amp - p) : strlen(p);
        if (plen >= klen + 1 && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            url_decode_n(p + klen + 1, plen - klen - 1, out, n);
            return 1;
        }
        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Dates                                                               */
/* ------------------------------------------------------------------ */

int date_parse(const char *s, struct tm *out) {
    int y;
    int m;
    int d;
    int i;
    struct tm t;

    if (s == NULL || strlen(s) != 10 || s[4] != '-' || s[7] != '-') {
        return 0;
    }
    for (i = 0; i < 10; i++) {
        if (i != 4 && i != 7 && !isdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    if (sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3 || y < 1971 || y > 2100) {
        return 0;
    }
    memset(&t, 0, sizeof(t));
    t.tm_year = y - 1900;
    t.tm_mon = m - 1;
    t.tm_mday = d;
    t.tm_hour = 12; /* noon avoids daylight-saving edge cases */
    t.tm_isdst = -1;
    if (mktime(&t) == (time_t)-1) {
        return 0;
    }
    /* mktime normalises 2026-02-31 into March: reject such dates */
    if (t.tm_year != y - 1900 || t.tm_mon != m - 1 || t.tm_mday != d) {
        return 0;
    }
    if (out != NULL) {
        *out = t;
    }
    return 1;
}

void date_today(char *out) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    strftime(out, 11, "%Y-%m-%d", t);
}

void date_add_days(const char *in, int days, char *out) {
    struct tm t;
    if (!date_parse(in, &t)) {
        str_copy(out, 11, in);
        return;
    }
    t.tm_mday += days;
    t.tm_isdst = -1;
    mktime(&t);
    strftime(out, 11, "%Y-%m-%d", &t);
}

int date_diff_days(const char *from, const char *to) {
    struct tm a;
    struct tm b;
    double secs;

    if (!date_parse(from, &a) || !date_parse(to, &b)) {
        return 0;
    }
    secs = difftime(mktime(&b), mktime(&a));
    return (int)(secs / 86400.0 + (secs >= 0 ? 0.5 : -0.5));
}

int date_weekday(const char *s) {
    struct tm t;
    if (!date_parse(s, &t)) {
        return -1;
    }
    return (t.tm_wday + 6) % 7;
}

void date_pretty(const char *s, char *out, size_t n) {
    struct tm t;
    if (!date_parse(s, &t)) {
        str_copy(out, n, s);
        return;
    }
    strftime(out, n, "%a, %d %b %Y", &t);
}

int time_parse_hhmm(const char *s, int *minutes) {
    if (s == NULL || strlen(s) != 5 || s[2] != ':' ||
        !isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[1]) ||
        !isdigit((unsigned char)s[3]) || !isdigit((unsigned char)s[4])) {
        return 0;
    }
    {
        int h = (s[0] - '0') * 10 + (s[1] - '0');
        int m = (s[3] - '0') * 10 + (s[4] - '0');
        if (h > 23 || m > 59) {
            return 0;
        }
        if (minutes != NULL) {
            *minutes = h * 60 + m;
        }
    }
    return 1;
}

/* Hours from now until the given date+time (negative once it has passed) */
double hours_until(const char *date, const char *hhmm) {
    struct tm t;
    int mins;

    if (!date_parse(date, &t) || !time_parse_hhmm(hhmm, &mins)) {
        return -1e9;
    }
    t.tm_hour = mins / 60;
    t.tm_min = mins % 60;
    t.tm_sec = 0;
    t.tm_isdst = -1;
    return difftime(mktime(&t), time(NULL)) / 3600.0;
}

void format_timestamp(long t, char *out, size_t n) {
    time_t tt = (time_t)t;
    struct tm *tm = localtime(&tt);
    if (tm == NULL) {
        str_copy(out, n, "-");
        return;
    }
    strftime(out, n, "%d %b %Y, %H:%M", tm);
}
