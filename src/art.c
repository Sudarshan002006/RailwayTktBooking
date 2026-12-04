/*
 * art.c - Procedural SVG artwork, generated entirely by C.
 *
 * Clouds use SVG's fractal-noise filter (feTurbulence) shaped by a colour
 * matrix; stars, hills, birds, kites and the torn sky edge are placed with
 * a small pseudo-random generator so every picture is repeatable.
 */
#include "art.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SVG_OPEN(b, w, h) sb_printf((b), \
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 %d %d\" " \
    "preserveAspectRatio=\"xMidYMid slice\">", (w), (h))

/* ------------------------------------------------------------------ */
/* Repeatable pseudo-random numbers                                    */
/* ------------------------------------------------------------------ */

static unsigned long g_seed = 1;

static void rnd_seed(unsigned long s) { g_seed = s ? s : 1; }

static double rnd(void) {                     /* 0.0 .. 1.0 */
    g_seed = g_seed * 1103515245UL + 12345UL;
    return (double)((g_seed >> 16) & 0x7fff) / 32767.0;
}

static double rnd_range(double lo, double hi) { return lo + (hi - lo) * rnd(); }

static unsigned long hash_str(const char *s) {
    unsigned long h = 5381;
    for (; *s != '\0'; s++) {
        h = h * 33 + (unsigned char)*s;
    }
    return h;
}

void art_slug(const char *station, char *out, size_t n) {
    size_t o = 0;
    int dash = 0;
    for (; station != NULL && *station != '\0' && o + 1 < n; station++) {
        unsigned char c = (unsigned char)*station;
        if (isalnum(c)) {
            out[o++] = (char)tolower(c);
            dash = 0;
        } else if (!dash && o > 0) {
            out[o++] = '-';
            dash = 1;
        }
    }
    while (o > 0 && out[o - 1] == '-') {
        o--;
    }
    out[o] = '\0';
}

/* ------------------------------------------------------------------ */
/* Shared pieces                                                       */
/* ------------------------------------------------------------------ */

/*
 * Cloud filter "cl": one pass of fractal noise is shaped twice - into a
 * soft blue-grey shadow layer (pushed away from the light by shade_dx,
 * shade_dy) and into the bright white tops - and the two are merged.
 * Sharing the single noise pass keeps the picture quick to paint.
 */
static void cloud_filters(StrBuf *b, int w, int h, int seed, double freq_x, double freq_y,
                          double density, int shade_dx, int shade_dy) {
    sb_printf(b,
        "<filter id=\"cl\" filterUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"%d\" height=\"%d\">"
        "<feTurbulence type=\"fractalNoise\" baseFrequency=\"%.4f %.4f\" numOctaves=\"4\" seed=\"%d\" "
        "stitchTiles=\"stitch\" result=\"n\"/>"
        "<feColorMatrix in=\"n\" type=\"matrix\" values=\"0 0 0 0 .62 0 0 0 0 .70 0 0 0 0 .83 %.2f 0 0 0 %.2f\"/>"
        "<feOffset dx=\"%d\" dy=\"%d\"/><feGaussianBlur stdDeviation=\"6\" result=\"s\"/>"
        "<feColorMatrix in=\"n\" type=\"matrix\" values=\"0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 %.2f 0 0 0 %.2f\" result=\"w\"/>"
        "<feMerge><feMergeNode in=\"s\"/><feMergeNode in=\"w\"/></feMerge></filter>",
        w, h, freq_x, freq_y, seed, density, -density * 0.46, shade_dx, shade_dy, density, -density * 0.49);
}

/* Rolling hills: a closed path from x=0 to x=w with gentle random bumps */
static void hills(StrBuf *b, int w, int h, double base, double amp, int bumps, const char *fill) {
    int i;
    double step = (double)w / bumps;
    double prev_y = base;
    sb_printf(b, "<path fill=\"%s\" d=\"M0 %d L0 %.1f", fill, h, base);
    for (i = 1; i <= bumps; i++) {
        double x = step * i;
        double y = base - amp * (0.4 + 0.6 * rnd());
        sb_printf(b, " Q%.1f %.1f %.1f %.1f", x - step / 2, y - amp * 0.35, x, (y + prev_y) / 2 + amp * 0.2);
        prev_y = y;
    }
    sb_printf(b, " L%d %d Z\"/>", w, h);
}

/* Plain white stars. Nothing in the artwork is animated: a moving part would
   make the browser repaint the whole picture, filters included, every frame. */
static void stars(StrBuf *b, int w, int h, int count) {
    int i;
    for (i = 0; i < count; i++) {
        double x = rnd_range(0, w);
        double y = rnd_range(0, h);
        double r = rnd() < 0.92 ? rnd_range(0.4, 1.2) : rnd_range(1.3, 2.2);
        sb_printf(b, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.2f\" fill=\"#fff\" opacity=\"%.2f\"/>",
                  x, y, r, rnd_range(0.35, 1.0));
    }
}

/* ------------------------------------------------------------------ */
/* Small sky details shared by several pictures                        */
/* ------------------------------------------------------------------ */

/* A loose flock of distant birds: each one is two shallow wing strokes */
static void birds(StrBuf *b, double cx, double cy, int count, double size, const char *ink, double opacity) {
    int i;
    sb_printf(b, "<g fill=\"none\" stroke=\"%s\" stroke-width=\"%.1f\" stroke-linecap=\"round\" opacity=\"%.2f\">",
              ink, size * 0.16, opacity);
    for (i = 0; i < count; i++) {
        double x = cx + i * size * 2.6 + rnd_range(-size, size);
        double y = cy - fabs(i - count / 2.0) * size * 0.9 + rnd_range(-size, size);
        double s = size * rnd_range(0.7, 1.15);
        sb_printf(b, "<path d=\"M%.1f %.1f q%.1f %.1f %.1f %.1f q%.1f %.1f %.1f %.1f\"/>",
                  x - s, y, s * 0.5, -s * 0.55, s, s * 0.1, s * 0.5, -s * 0.65, s, -s * 0.1);
    }
    sb_puts(b, "</g>");
}

/* A paper kite (patang) on a long curved string with a ribbon tail */
static void kite(StrBuf *b, double x, double y, double s, double tilt, const char *c1, const char *c2,
                 double string_x, double string_y) {
    sb_printf(b, "<path d=\"M%.1f %.1f Q%.1f %.1f %.1f %.1f\" fill=\"none\" stroke=\"#fff\" stroke-width=\".7\" opacity=\".55\"/>",
              x, y + s, (x + string_x) / 2 + 30, (y + string_y) / 2 + 40, string_x, string_y);
    sb_printf(b, "<g transform=\"translate(%.1f %.1f) rotate(%.0f)\">"
                 "<path d=\"M0 %.1f L%.1f 0 L0 %.1f L%.1f 0 Z\" fill=\"%s\"/>"
                 "<path d=\"M0 %.1f L%.1f 0 L0 %.1f Z\" fill=\"%s\"/>"
                 "<path d=\"M0 %.1f V%.1f M%.1f 0 H%.1f\" stroke=\"#fff\" stroke-width=\".6\" opacity=\".7\"/>"
                 "<path d=\"M0 %.1f q%.1f %.1f 0 %.1f t0 %.1f\" fill=\"none\" stroke=\"%s\" stroke-width=\"1.4\" "
                 "stroke-linecap=\"round\"/></g>",
              x, y, tilt,
              -s, s * 0.8, s, -s * 0.8, c1,
              -s, s * 0.8, s, c2,
              -s, s, -s * 0.8, s * 0.8,
              s, s * 0.5, s * 0.7, s * 1.4, s * 1.4, c2);
}

/* ------------------------------------------------------------------ */
/* Sky (hero background)                                               */
/* ------------------------------------------------------------------ */

/*
 * Daylight sky, lit from the upper right: a deep-blue zenith fading to a
 * warm haze at the horizon, thin cirrus streaks high up, cumulus with a
 * shadow side, five ranges of hills fading with distance, a flock of
 * birds and three paper kites. (The sun itself is drawn by the page so it
 * can glow and turn without redrawing this picture.)
 */
static void art_sky(StrBuf *b) {
    static const char *range[] = {"#bcd3e8", "#a3c1dd", "#86aacd", "#6a91b8", "#4f779f"};
    int i;
    rnd_seed(42);
    SVG_OPEN(b, 1600, 900);
    sb_puts(b, "<defs>"
        "<linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#1558bd\"/><stop offset=\".3\" stop-color=\"#3d86dc\"/>"
        "<stop offset=\".58\" stop-color=\"#7fb5ec\"/><stop offset=\".78\" stop-color=\"#c4def5\"/>"
        "<stop offset=\".88\" stop-color=\"#f6ead9\"/><stop offset=\"1\" stop-color=\"#f9e3c8\"/></linearGradient>"
        /* warm light pouring in from the sun's side */
        "<radialGradient id=\"sun\" cx=\".8\" cy=\".2\" r=\".62\">"
        "<stop offset=\"0\" stop-color=\"#fff6d8\" stop-opacity=\".85\"/>"
        "<stop offset=\".22\" stop-color=\"#ffeec2\" stop-opacity=\".4\"/>"
        "<stop offset=\".6\" stop-color=\"#fff\" stop-opacity=\".08\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\" stop-opacity=\"0\"/></radialGradient>"
        /* a cooler, darker corner away from the light */
        "<radialGradient id=\"cool\" cx=\".05\" cy=\"0\" r=\".7\">"
        "<stop offset=\"0\" stop-color=\"#0b3f96\" stop-opacity=\".55\"/>"
        "<stop offset=\"1\" stop-color=\"#0b3f96\" stop-opacity=\"0\"/></radialGradient>"
        "<linearGradient id=\"mg\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\".18\"/>"
        "<stop offset=\".5\" stop-color=\"#fff\" stop-opacity=\".85\"/>"
        "<stop offset=\".86\" stop-color=\"#fff\" stop-opacity=\"1\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\" stop-opacity=\".5\"/></linearGradient>"
        "<mask id=\"m\"><rect width=\"1600\" height=\"900\" fill=\"url(#mg)\"/></mask>"
        "<linearGradient id=\"hz\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\"0\"/>"
        "<stop offset=\".7\" stop-color=\"#fff4e2\" stop-opacity=\".75\"/>"
        "<stop offset=\"1\" stop-color=\"#fff4e2\" stop-opacity=\".2\"/></linearGradient>"
        /* high cirrus: noise stretched sideways into fine streaks */
        "<filter id=\"ci\" filterUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"1600\" height=\"420\">"
        "<feTurbulence type=\"fractalNoise\" baseFrequency=\".0011 .019\" numOctaves=\"3\" seed=\"23\"/>"
        "<feColorMatrix type=\"matrix\" values=\"0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 2.4 0 0 0 -1.28\"/>"
        "<feGaussianBlur stdDeviation=\"1.6\"/></filter>"
        "<linearGradient id=\"cf\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\".9\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\" stop-opacity=\"0\"/></linearGradient>"
        "<mask id=\"cm\"><rect width=\"1600\" height=\"420\" fill=\"url(#cf)\"/></mask>");
    cloud_filters(b, 1600, 900, 7, 0.0026, 0.0068, 3.3, -12, 16);
    sb_puts(b, "</defs><rect width=\"1600\" height=\"900\" fill=\"url(#g)\"/>"
        "<rect width=\"1600\" height=\"900\" fill=\"url(#cool)\"/>"
        "<rect width=\"1600\" height=\"900\" fill=\"url(#sun)\"/>"
        "<g mask=\"url(#cm)\" opacity=\".5\"><rect width=\"1600\" height=\"420\" filter=\"url(#ci)\"/></g>"
        "<g mask=\"url(#m)\"><rect width=\"1600\" height=\"900\" filter=\"url(#cl)\"/></g>");
    birds(b, 300, 250, 7, 9, "#1c3f73", 0.5);
    birds(b, 980, 420, 5, 6, "#1c3f73", 0.38);
    kite(b, 1130, 560, 13, 22, "#f47216", "#ffb347", 1010, 800);
    kite(b, 1262, 604, 10, -16, "#12805c", "#7bd3a8", 1175, 815);
    kite(b, 1390, 535, 11, 12, "#d6336c", "#ffd24a", 1330, 820);
    sb_puts(b, "<rect y=\"560\" width=\"1600\" height=\"260\" fill=\"url(#hz)\"/>");
    for (i = 0; i < 5; i++) {
        hills(b, 1600, 900, 742 + i * 26, 74 - i * 9, 7 + i * 3, range[i]);
        if (i < 3) {                               /* mist lying between the far ranges */
            sb_printf(b, "<rect y=\"%d\" width=\"1600\" height=\"60\" fill=\"url(#hz)\" opacity=\".45\"/>", 700 + i * 26);
        }
    }
    sb_puts(b, "</svg>");
}

/* Transparent, horizontally tileable cloud layer that the page slides along */
static void art_clouds(StrBuf *b) {
    sb_puts(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 1600 500\" "
               "preserveAspectRatio=\"none\"><defs>");
    cloud_filters(b, 1600, 500, 19, 0.0030, 0.0090, 2.6, -10, 15);
    sb_puts(b, "<linearGradient id=\"f\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\"0\"/>"
        "<stop offset=\".35\" stop-color=\"#fff\" stop-opacity=\"1\"/>"
        "<stop offset=\".8\" stop-color=\"#fff\" stop-opacity=\"1\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\" stop-opacity=\"0\"/></linearGradient>"
        "<mask id=\"m\"><rect width=\"1600\" height=\"500\" fill=\"url(#f)\"/></mask></defs>"
        "<g mask=\"url(#m)\"><rect width=\"1600\" height=\"500\" filter=\"url(#cl)\"/></g></svg>");
}

/* ------------------------------------------------------------------ */
/* Night sky                                                           */
/* ------------------------------------------------------------------ */

static void night_defs(StrBuf *b, int w, int h) {
    sb_printf(b, "<linearGradient id=\"n\" x1=\"0\" y1=\"0\" x2=\".25\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#02040d\"/><stop offset=\".45\" stop-color=\"#0a1130\"/>"
        "<stop offset=\".8\" stop-color=\"#1a2760\"/><stop offset=\"1\" stop-color=\"#3a3a78\"/></linearGradient>"
        "<filter id=\"neb\" filterUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"%d\" height=\"%d\">"
        "<feTurbulence type=\"fractalNoise\" baseFrequency=\".0016 .0032\" numOctaves=\"3\" seed=\"3\"/>"
        "<feColorMatrix type=\"matrix\" values=\"0 0 0 0 .48 0 0 0 0 .42 0 0 0 0 .92 1.4 0 0 0 -.62\"/></filter>",
        w, h);
}

/* Stars in three tints; the largest get a four-point sparkle */
static void star_field(StrBuf *b, int w, int h, int count) {
    static const char *tint[] = {"#ffffff", "#ffffff", "#cfe0ff", "#ffe9c4", "#ffffff", "#b9d2ff"};
    int i;
    for (i = 0; i < count; i++) {
        double x = rnd_range(0, w);
        double y = rnd_range(0, h) * rnd_range(0.55, 1.0);     /* thinner towards the horizon */
        double k = rnd();
        const char *c = tint[(int)(rnd() * 5.99)];
        double o = rnd_range(0.35, 1.0);
        if (k > 0.985) {
            double r = rnd_range(5, 9);
            sb_printf(b, "<path d=\"M%.1f %.1f l%.1f %.1f l%.1f %.1f l%.1f %.1f l%.1f %.1f l%.1f %.1f l%.1f %.1f l%.1f %.1f Z\" "
                         "fill=\"%s\" opacity=\"%.2f\"/>",
                      x, y - r, r * 0.16, r * 0.84, r * 0.84, r * 0.16, -r * 0.84, r * 0.16, -r * 0.16, r * 0.84,
                      -r * 0.16, -r * 0.84, -r * 0.84, -r * 0.16, r * 0.84, -r * 0.16, c, o);
        } else {
            sb_printf(b, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.2f\" fill=\"%s\" opacity=\"%.2f\"/>",
                      x, y, k > 0.9 ? rnd_range(1.3, 2.1) : rnd_range(0.4, 1.15), c, o);
        }
    }
}

/*
 * Night: a crescent moon with a halo and earthshine, a faint milky band
 * of extra stars running diagonally, tinted stars, one shooting star, a
 * warm afterglow on the horizon and village lights on the far hills.
 */
static void art_night(StrBuf *b) {
    int i;
    rnd_seed(2024);
    SVG_OPEN(b, 1600, 900);
    sb_puts(b, "<defs>");
    night_defs(b, 1600, 900);
    sb_puts(b,
        "<radialGradient id=\"halo\"><stop offset=\"0\" stop-color=\"#dfe6ff\" stop-opacity=\".5\"/>"
        "<stop offset=\".35\" stop-color=\"#9fb2ff\" stop-opacity=\".16\"/>"
        "<stop offset=\"1\" stop-color=\"#9fb2ff\" stop-opacity=\"0\"/></radialGradient>"
        "<linearGradient id=\"band\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#8f9bff\" stop-opacity=\"0\"/>"
        "<stop offset=\".5\" stop-color=\"#aab4ff\" stop-opacity=\".16\"/>"
        "<stop offset=\"1\" stop-color=\"#8f9bff\" stop-opacity=\"0\"/></linearGradient>"
        "<linearGradient id=\"dusk\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#ff9a5a\" stop-opacity=\"0\"/>"
        "<stop offset=\"1\" stop-color=\"#ff9a5a\" stop-opacity=\".3\"/></linearGradient>"
        "<linearGradient id=\"trail\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"0\">"
        "<stop offset=\"0\" stop-color=\"#fff\" stop-opacity=\"0\"/>"
        "<stop offset=\"1\" stop-color=\"#fff\" stop-opacity=\".9\"/></linearGradient>"
        "<clipPath id=\"moon\"><circle cx=\"1120\" cy=\"330\" r=\"44\"/></clipPath>"
        "</defs><rect width=\"1600\" height=\"900\" fill=\"url(#n)\"/>"
        "<rect width=\"1600\" height=\"900\" filter=\"url(#neb)\" opacity=\".55\"/>"
        "<rect x=\"-400\" y=\"250\" width=\"2400\" height=\"260\" fill=\"url(#band)\" transform=\"rotate(-24 800 450)\"/>"
        "<rect y=\"640\" width=\"1600\" height=\"200\" fill=\"url(#dusk)\"/>");
    star_field(b, 1600, 860, 380);
    /* the milky band: many faint stars scattered close to one diagonal line */
    sb_puts(b, "<g fill=\"#dfe6ff\" transform=\"rotate(-24 800 450)\">");
    for (i = 0; i < 260; i++) {
        double x = rnd_range(-300, 1900);
        double y = 380 + (rnd() + rnd() + rnd() - 1.5) * 150;
        sb_printf(b, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.2f\" opacity=\"%.2f\"/>",
                  x, y, rnd_range(0.3, 0.9), rnd_range(0.25, 0.8));
    }
    sb_puts(b, "</g>");
    sb_puts(b, "<path d=\"M330 150 L470 196\" stroke=\"url(#trail)\" stroke-width=\"2\" stroke-linecap=\"round\"/>"
               "<circle cx=\"470\" cy=\"196\" r=\"2.2\" fill=\"#fff\"/>"
               /* moon: halo, earthshine on the dark side, bright crescent, two soft craters */
               "<circle cx=\"1120\" cy=\"330\" r=\"170\" fill=\"url(#halo)\"/>"
               "<circle cx=\"1120\" cy=\"330\" r=\"44\" fill=\"#f6f1e2\"/>"
               "<circle cx=\"1096\" cy=\"346\" r=\"6\" fill=\"#d9d2bd\" opacity=\".55\"/>"
               "<circle cx=\"1104\" cy=\"318\" r=\"3.5\" fill=\"#d9d2bd\" opacity=\".5\"/>"
               "<circle cx=\"1090\" cy=\"326\" r=\"2.2\" fill=\"#d9d2bd\" opacity=\".5\"/>"
               "<g clip-path=\"url(#moon)\"><circle cx=\"1142\" cy=\"314\" r=\"45\" fill=\"#1c2654\"/></g>");
    hills(b, 1600, 900, 770, 70, 8, "#141c44");
    for (i = 0; i < 46; i++) {                     /* village lights */
        double x = rnd_range(0, 1600);
        sb_printf(b, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\" fill=\"#ffd27a\" opacity=\"%.2f\"/>",
                  x + rnd_range(-14, 14), rnd_range(772, 800), rnd_range(0.8, 1.7), rnd_range(0.45, 0.95));
    }
    hills(b, 1600, 900, 806, 56, 11, "#0b1230");
    hills(b, 1600, 900, 846, 40, 15, "#060a1c");
    sb_puts(b, "</svg>");
}

/* ------------------------------------------------------------------ */
/* Torn paper: daylight sky ripping open into a starry night (CTA)     */
/* ------------------------------------------------------------------ */

static void art_tear(StrBuf *b) {
    double y;
    double pts_x[80];
    double pts_y[80];
    int n = 0;
    int i;

    rnd_seed(77);
    for (y = -20; y <= 620 && n < 80; y += 13) {
        pts_x[n] = 900 + 70 * sin(y / 95.0) + 30 * sin(y / 31.0) + rnd_range(-12, 12);
        pts_y[n] = y;
        n++;
    }
    SVG_OPEN(b, 1600, 600);
    sb_puts(b, "<defs><linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#2a78d6\"/><stop offset=\"1\" stop-color=\"#a9d0f2\"/></linearGradient>");
    cloud_filters(b, 1600, 600, 11, 0.0035, 0.0080, 3.0, -10, 14);
    night_defs(b, 1600, 600);
    sb_puts(b, "<clipPath id=\"c\"><path d=\"M1600 -20");
    for (i = 0; i < n; i++) {
        sb_printf(b, " L%.1f %.1f", pts_x[i], pts_y[i]);
    }
    sb_puts(b, " L1600 620 Z\"/></clipPath>"
        "<filter id=\"sh\"><feDropShadow dx=\"-6\" dy=\"0\" stdDeviation=\"6\" flood-opacity=\".35\"/></filter>"
        "</defs><rect width=\"1600\" height=\"600\" fill=\"url(#g)\"/>"
        "<rect width=\"1600\" height=\"600\" filter=\"url(#cl)\"/>"
        "<g clip-path=\"url(#c)\"><rect width=\"1600\" height=\"600\" fill=\"url(#n)\"/>"
        "<rect width=\"1600\" height=\"600\" filter=\"url(#neb)\" opacity=\".6\"/>");
    stars(b, 1600, 600, 260);
    sb_puts(b, "</g><path filter=\"url(#sh)\" fill=\"none\" stroke=\"#f8f6f0\" stroke-width=\"9\" "
               "stroke-linejoin=\"round\" d=\"M");
    for (i = 0; i < n; i++) {
        sb_printf(b, "%s%.1f %.1f", i ? " L" : "", pts_x[i] - 2, pts_y[i]);
    }
    sb_puts(b, "\"/></svg>");
}

/* ------------------------------------------------------------------ */
/* Modern high-speed train (side view, facing right)                   */
/* ------------------------------------------------------------------ */

static void art_train(StrBuf *b) {
    /* Layout (all in viewBox units): two cab cars with a 120-wide nose each,
       four plain coaches between them. Body y 18..96, wheels touch y 121. */
    const int cars = 6;
    const int nose = 120;          /* length of the streamlined cab end   */
    const int end_len = 254;       /* cab car = nose + passenger section  */
    const int mid_len = 176;       /* ordinary coach                      */
    int c;
    int i;

    sb_puts(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 1220 124\"><defs>"
        /* body shell: grey roof fairing, bright shoulder, shaded lower side */
        "<linearGradient id=\"tb\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"18\" x2=\"0\" y2=\"96\">"
        "<stop offset=\"0\" stop-color=\"#8f9aa9\"/><stop offset=\".07\" stop-color=\"#c9d0d9\"/>"
        "<stop offset=\".11\" stop-color=\"#ffffff\"/><stop offset=\".55\" stop-color=\"#f3f5f8\"/>"
        "<stop offset=\"1\" stop-color=\"#d3d9e1\"/></linearGradient>"
        /* saffron livery band */
        "<linearGradient id=\"ts\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"58\" x2=\"0\" y2=\"88\">"
        "<stop offset=\"0\" stop-color=\"#ff9a3c\"/><stop offset=\".5\" stop-color=\"#f47216\"/>"
        "<stop offset=\"1\" stop-color=\"#d9560b\"/></linearGradient>"
        /* tinted side glass */
        "<linearGradient id=\"tg\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"36\" x2=\"0\" y2=\"60\">"
        "<stop offset=\"0\" stop-color=\"#4a6a92\"/><stop offset=\".45\" stop-color=\"#1e2f4c\"/>"
        "<stop offset=\"1\" stop-color=\"#0d1524\"/></linearGradient>"
        /* windscreen glass */
        "<linearGradient id=\"tw\" gradientUnits=\"userSpaceOnUse\" x1=\"1130\" y1=\"24\" x2=\"1180\" y2=\"66\">"
        "<stop offset=\"0\" stop-color=\"#5b7ea8\"/><stop offset=\".4\" stop-color=\"#1c2a44\"/>"
        "<stop offset=\"1\" stop-color=\"#0a101c\"/></linearGradient>"
        /* under-frame boxes and wheel tread */
        "<linearGradient id=\"tu\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#4b5462\"/><stop offset=\"1\" stop-color=\"#232831\"/></linearGradient>"
        "<radialGradient id=\"tr\"><stop offset=\".55\" stop-color=\"#353d4a\"/>"
        "<stop offset=\".8\" stop-color=\"#9aa4b2\"/><stop offset=\"1\" stop-color=\"#1a1e26\"/></radialGradient>"
        "<clipPath id=\"tk\"><path d=\"M1096 18 L1114 18 C1148 18 1178 36 1196 60 "
        "C1208 72 1216 80 1214 88 C1213 94 1206 97 1196 97 L1096 97 Z\"/></clipPath>");

    /* one bogie, centred on x=0: two wheelsets, frame, axle boxes, springs */
    sb_puts(b, "<g id=\"tbg\">");
    for (i = -1; i <= 1; i += 2) {                 /* wheels: tread, rim, disc */
        sb_printf(b, "<circle cx=\"%d\" cy=\"112\" r=\"9\" fill=\"url(#tr)\"/>"
                     "<circle cx=\"%d\" cy=\"112\" r=\"5.2\" fill=\"#2a303b\" stroke=\"#6c7685\" stroke-width=\".7\"/>",
                  i * 12, i * 12);
    }
    sb_puts(b, "<path d=\"M-25 103.5 H25 L22 108 H8 L5 112 H-5 L-8 108 H-22 Z\" fill=\"#3d4552\"/>"
               "<path d=\"M-25 103.5 H25\" stroke=\"#6f7988\" stroke-width=\".8\"/>"
               /* air spring and a diagonal damper */
               "<rect x=\"-5\" y=\"98.5\" width=\"10\" height=\"6\" rx=\"2\" fill=\"#1d2129\"/>"
               "<path d=\"M-3 100.5h6m-6 2h6\" stroke=\"#59616e\" stroke-width=\".6\"/>"
               "<path d=\"M7 110.5 L17 105\" stroke=\"#c9a23a\" stroke-width=\"1.3\" stroke-linecap=\"round\"/>");
    for (i = -1; i <= 1; i += 2) {                 /* coil spring, axle box, hub */
        int wx = i * 12;
        sb_printf(b, "<path d=\"M%d 104.6h5m-5 1.3h5m-5 1.3h5\" stroke=\"#aeb6c2\" stroke-width=\".6\"/>"
                     "<rect x=\"%d\" y=\"108.5\" width=\"8\" height=\"7\" rx=\"1.4\" fill=\"#596372\"/>"
                     "<circle cx=\"%d\" cy=\"112\" r=\"1.8\" fill=\"#c3cad4\"/>",
                  wx - 2, wx - 4, wx);
    }
    sb_puts(b, "</g>");

    /* the streamlined cab end, drawn facing right; mirrored for the tail */
    sb_puts(b, "<g id=\"tc\">"
        /* pilot / front valance under the nose */
        "<path d=\"M1096 96 H1205 C1203 102 1194 106 1182 106 L1096 103 Z\" fill=\"#2b313b\"/>"
        "<g clip-path=\"url(#tk)\">"
        "<rect x=\"1094\" y=\"16\" width=\"126\" height=\"84\" fill=\"url(#tb)\"/>"
        /* grey roof fairing carried down the nose along the roof line */
        "<path d=\"M1110 18 H1114 C1148 18 1178 36 1196 60\" fill=\"none\" stroke=\"#aab3bf\" stroke-width=\"12\"/>"
        /* saffron band swelling up to wrap the nose, grey lower band */
        "<path d=\"M1096 72 C1120 72 1130 61 1150 61 L1222 61 V86 H1096 Z\" fill=\"url(#ts)\"/>"
        "<path d=\"M1096 69.3 C1119 69.3 1129 58.3 1149 58.3 H1160\" fill=\"none\" stroke=\"#5b6470\" stroke-width=\"1.4\"/>"
        "<rect x=\"1094\" y=\"86\" width=\"128\" height=\"12\" fill=\"#4a525e\"/>"
        /* coupler cover: lighter hatch on the pointed lower nose */
        "<path d=\"M1199 98 V90 Q1207 87.5 1216 87.5 V98 Z\" fill=\"#77818f\"/>"
        "<path d=\"M1199 98 V90 Q1207 87.5 1216 87.5 M1206 88.6 V98\" fill=\"none\" stroke=\"#2f353f\" stroke-width=\".7\"/>"
        /* soft shading where the nose turns away from the viewer */
        "<path d=\"M1170 18 C1196 40 1212 70 1212 98 H1222 V18 Z\" fill=\"#1b2433\" opacity=\".10\"/>"
        "</g>"
        "<path d=\"M1096 18 L1114 18 C1148 18 1178 36 1196 60 C1208 72 1216 80 1214 88 "
        "C1213 94 1206 97 1196 97 L1096 97\" fill=\"none\" stroke=\"#8792a1\" stroke-width=\".8\"/>");
    sb_puts(b,
        /* wrap-around windscreen with frame, reflection and wiper */
        "<path d=\"M1128 25 C1152 25 1177 41 1193 62 L1154 62 C1142 62 1135 50 1128 25 Z\" "
        "fill=\"url(#tw)\" stroke=\"#0b0f17\" stroke-width=\"1.2\" stroke-linejoin=\"round\"/>"
        "<path d=\"M1134 28 C1150 29 1166 38 1178 50 L1170 50 C1160 41 1148 34 1136 33 Z\" fill=\"#fff\" opacity=\".22\"/>"
        "<path d=\"M1150 60 L1166 44\" stroke=\"#05070b\" stroke-width=\"1\" stroke-linecap=\"round\"/>"
        /* cab side window and cab door seam */
        "<path d=\"M1104 35 Q1104 33 1106 33 H1121 Q1124 33 1125 36 L1130 53 Q1130.5 55 1128 55 H1106 "
        "Q1104 55 1104 53 Z\" fill=\"url(#tg)\" stroke=\"#0b0f17\" stroke-width=\".8\"/>"
        "<path d=\"M1107 52 L1112 36\" stroke=\"#fff\" stroke-width=\"1.6\" opacity=\".2\"/>"
        "<path d=\"M1100 29 V94 M1134 62 V94\" stroke=\"#7d8794\" stroke-width=\".6\" opacity=\".7\"/>"
        /* LED headlight cluster in a dark pod, plus a small marker light */
        "<path d=\"M1171 66.5 L1199 68 Q1205 72.5 1204.5 76.5 L1177 73.5 Q1172 71 1171 66.5 Z\" "
        "fill=\"#161b25\" stroke=\"#3a4250\" stroke-width=\".6\"/>"
        "<circle cx=\"1182\" cy=\"70.3\" r=\"3.6\" fill=\"#fff3b0\" opacity=\".35\"/>"
        "<circle cx=\"1182\" cy=\"70.3\" r=\"2\" fill=\"#fffdf0\"/>"
        "<circle cx=\"1190\" cy=\"71.3\" r=\"2\" fill=\"#fffdf0\"/>"
        "<circle cx=\"1197.5\" cy=\"72.3\" r=\"1.6\" fill=\"#dfe9ff\"/>"
        "<circle cx=\"1207\" cy=\"81.5\" r=\"1.7\" fill=\"#ffc04d\" stroke=\"#7a4a08\" stroke-width=\".4\"/>"
        /* roof seam and horn hint above the cab */
        "<path d=\"M1096 24.5 H1118\" stroke=\"#aab3bf\" stroke-width=\".6\"/>"
        "</g></defs>");

    for (c = 0; c < cars; c++) {
        /* passenger (straight) section of this car runs from sx to ex */
        int x0 = c == 0 ? 4 : 4 + end_len + (c - 1) * mid_len;
        int sx = c == 0 ? x0 + nose : x0;
        int ex = c == 0 ? x0 + end_len : (c == cars - 1 ? x0 + end_len - nose : x0 + mid_len);
        int bx0 = sx + (c > 0 ? 3 : 0);            /* body is inset at the gangways */
        int bx1 = ex - (c < cars - 1 ? 3 : 0);
        int bg1 = c == 0 ? 70 : sx + 36;           /* bogie centres */
        int bg2 = c == cars - 1 ? 1150 : ex - 36;
        int band_x = sx + 28;
        int band_w = ex - sx - 56;
        int nwin = band_w / 23;
        double win_w = (band_w - 4 - (nwin - 1) * 3) / (double)nwin;
        int x;

        /* under-frame: side skirt and equipment boxes between the bogies */
        sb_printf(b, "<rect x=\"%d\" y=\"95\" width=\"%d\" height=\"7\" fill=\"#333a45\"/>", bx0 + 1, bx1 - bx0 - 2);
        for (x = bg1 + 28, i = 0; x + 22 <= bg2 - 27; x += 25, i++) {
            sb_printf(b, "<rect x=\"%d\" y=\"100\" width=\"22\" height=\"%d\" rx=\"1\" fill=\"url(#tu)\"/>"
                         "<path d=\"M%d 104h14m-14 2.2h14\" stroke=\"#6b7482\" stroke-width=\".6\"/>",
                      x, i % 2 ? 9 : 11, x + 4);
        }
        sb_printf(b, "<use href=\"#tbg\" x=\"%d\"/><use href=\"#tbg\" x=\"%d\"/>", bg1, bg2);

        /* body shell with pinstripe, saffron band and grey lower band */
        sb_printf(b, "<rect x=\"%d\" y=\"18\" width=\"%d\" height=\"78\" fill=\"url(#tb)\"/>"
                     "<rect x=\"%d\" y=\"68.6\" width=\"%d\" height=\"1.4\" fill=\"#5b6470\"/>"
                     "<rect x=\"%d\" y=\"72\" width=\"%d\" height=\"14\" fill=\"url(#ts)\"/>"
                     "<rect x=\"%d\" y=\"86\" width=\"%d\" height=\"10\" fill=\"#4a525e\"/>"
                     "<path d=\"M%d 18.4H%d M%d 96H%d\" stroke=\"#8792a1\" stroke-width=\".8\"/>"
                     "<path d=\"M%d 24.5H%d\" stroke=\"#aab3bf\" stroke-width=\".6\"/>",
                  bx0, bx1 - bx0, bx0, bx1 - bx0, bx0, bx1 - bx0, bx0, bx1 - bx0,
                  bx0, bx1, bx0, bx1, bx0, bx1);

        /* roof fairing panel lines */
        sb_puts(b, "<path stroke=\"#6f7a89\" stroke-width=\".5\" opacity=\".6\" d=\"");
        for (x = bx0 + 12; x < bx1 - 4; x += 20) {
            sb_printf(b, "M%d 19v5", x);
        }
        sb_puts(b, "\"/>");

        /* flush tinted window band: individual panes with slim pillars */
        sb_printf(b, "<rect x=\"%d\" y=\"36\" width=\"%d\" height=\"24\" rx=\"4\" fill=\"#10151f\"/>", band_x, band_w);
        for (i = 0; i < nwin; i++) {
            double wx = band_x + 2 + i * (win_w + 3);
            sb_printf(b, "<rect x=\"%.1f\" y=\"38\" width=\"%.1f\" height=\"20\" rx=\"2.5\" fill=\"url(#tg)\"/>"
                         "<path d=\"M%.1f 56 L%.1f 40 h4 L%.1f 56 Z\" fill=\"#fff\" opacity=\".13\"/>",
                      wx, win_w, wx + 3, wx + 9, wx + 7);
        }
        sb_printf(b, "<path d=\"M%d 38.6H%d\" stroke=\"#9fc0e6\" stroke-width=\".6\" opacity=\".55\"/>",
                  band_x + 4, band_x + band_w - 4);

        /* plug doors at both ends: thin outline, door window, handle, step */
        for (i = 0; i < 2; i++) {
            int dx = i == 0 ? sx + 9 : ex - 23;
            sb_printf(b, "<rect x=\"%d\" y=\"29\" width=\"14\" height=\"66\" rx=\"2\" fill=\"#fff\" fill-opacity=\".08\" "
                         "stroke=\"#6f7a89\" stroke-width=\".7\"/>"
                         "<rect x=\"%d\" y=\"36\" width=\"8\" height=\"24\" rx=\"2.5\" fill=\"url(#tg)\" "
                         "stroke=\"#10151f\" stroke-width=\".8\"/>"
                         "<path d=\"M%d 56 L%d 40\" stroke=\"#fff\" stroke-width=\"1.2\" opacity=\".18\"/>"
                         "<path d=\"M%d 64v5\" stroke=\"#4a525e\" stroke-width=\"1.1\" stroke-linecap=\"round\"/>"
                         "<rect x=\"%d\" y=\"95\" width=\"16\" height=\"2\" fill=\"#c8ced6\"/>",
                      dx, dx + 3, dx + 5, dx + 9, dx + (i == 0 ? 11 : 3), dx - 1);
        }

        /* roof-mounted AC units with louvres */
        for (x = (sx + ex) / 2 - (nwin > 3 ? 46 : 18); x + 36 < ex - 10; x += 56) {
            sb_printf(b, "<path d=\"M%d 18 l2 -5.5 h32 l2 5.5 Z\" fill=\"#b4bcc7\" stroke=\"#7c8695\" stroke-width=\".6\"/>"
                         "<path d=\"M%d 14.4h20m-20 1.8h20\" stroke=\"#6f7a89\" stroke-width=\".6\"/>",
                      x, x + 8);
            if (nwin <= 3) {
                break;                              /* cab cars carry a single unit */
            }
        }

        /* single-arm pantograph on the second and fifth cars */
        if (c == 1 || c == cars - 2) {
            int px = ex - 26;
            sb_printf(b, "<path d=\"M%d 18v-3m12 3v-3\" stroke=\"#a8553a\" stroke-width=\"2\"/>"
                         "<path d=\"M%d 15h20\" stroke=\"#4a525e\" stroke-width=\"1.6\"/>"
                         "<path d=\"M%d 15 L%d 9 L%d 3\" fill=\"none\" stroke=\"#3d4654\" stroke-width=\"1.5\" "
                         "stroke-linejoin=\"round\"/>"
                         "<path d=\"M%d 3h18\" stroke=\"#2a303b\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>",
                      px, px - 4, px + 12, px - 6, px + 6, px - 3);
        }

        /* gangway bellows towards the next car: dark, ribbed, slightly inset */
        if (c < cars - 1) {
            sb_printf(b, "<rect x=\"%d\" y=\"22\" width=\"6\" height=\"73\" fill=\"#1d222b\"/>"
                         "<path d=\"M%d 23v71m2 -71v71\" stroke=\"#4a525e\" stroke-width=\".6\"/>",
                      ex - 3, ex - 1);
        }
    }

    /* cab ends: the front as drawn, the tail mirrored with red tail lamps */
    sb_puts(b, "<use href=\"#tc\"/><use href=\"#tc\" transform=\"translate(1220 0) scale(-1 1)\"/>"
               "<circle cx=\"38\" cy=\"70.3\" r=\"2.1\" fill=\"#e23a2e\"/>"
               "<circle cx=\"30\" cy=\"71.3\" r=\"2.1\" fill=\"#e23a2e\"/>"
               "<circle cx=\"22.5\" cy=\"72.3\" r=\"1.7\" fill=\"#8e1d16\"/>"
               "<circle cx=\"13\" cy=\"81.5\" r=\"1.8\" fill=\"#e23a2e\"/>"
               /* the site's own name, small, on the leading coach */
               "<text x=\"1029\" y=\"66.6\" text-anchor=\"middle\" font-family=\"Arial,Helvetica,sans-serif\" "
               "font-size=\"6\" font-weight=\"700\" fill=\"#5b6470\" letter-spacing=\"1.5\">RAILTKT</text>"
               "</svg>");
}

/* ------------------------------------------------------------------ */
/* City scenes                                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *top;
    const char *mid;
    const char *low;
    const char *sun;
    const char *far;
    const char *ink;      /* landmark silhouette */
    const char *ground;
    int night;
} Palette;

static const Palette PALETTES[] = {
    {"#f7b267", "#f79d65", "#fde4c3", "#fff3d6", "#e39a7b", "#5a2f3e", "#3d2230", 0},  /* sunset   */
    {"#3f8fe0", "#89c2f2", "#e8f4fd", "#ffffff", "#9cc3e4", "#26405f", "#1e3348", 0},  /* noon     */
    {"#2b1b4f", "#a8467a", "#f6a35b", "#ffe1b0", "#7a3a6a", "#1c1230", "#140c22", 0},  /* dusk     */
    {"#070c22", "#1a2a5e", "#3b4f8f", "#f4f1e6", "#24356b", "#04060f", "#03040b", 1},  /* night    */
    {"#ffd1b3", "#ffb4a2", "#fff0e6", "#fffaf0", "#e8a598", "#6b3a4a", "#4a2633", 0}   /* dawn     */
};

static void ground_and_track(StrBuf *b, const Palette *p) {
    int x;
    sb_printf(b, "<rect y=\"400\" width=\"800\" height=\"100\" fill=\"%s\"/>", p->ground);
    sb_printf(b, "<g opacity=\".55\" stroke=\"%s\" stroke-width=\"3\">", p->night ? "#3b4f8f" : "#ffffff");
    for (x = -10; x < 810; x += 22) {
        sb_printf(b, "<line x1=\"%d\" y1=\"440\" x2=\"%d\" y2=\"452\"/>", x, x - 4);
    }
    sb_puts(b, "</g>");
    sb_printf(b, "<rect y=\"438\" width=\"800\" height=\"2.5\" fill=\"%s\" opacity=\".8\"/>"
                 "<rect y=\"450\" width=\"800\" height=\"2.5\" fill=\"%s\" opacity=\".8\"/>",
              p->night ? "#6b7fbf" : "#ffffff", p->night ? "#6b7fbf" : "#ffffff");
}

static void windows_grid(StrBuf *b, double x, double y, double w, double h, const Palette *p) {
    double wx;
    double wy;
    if (!p->night) {
        return;
    }
    for (wy = y + 8; wy < y + h - 8; wy += 14) {
        for (wx = x + 6; wx < x + w - 8; wx += 12) {
            if (rnd() < 0.45) {
                sb_printf(b, "<rect x=\"%.1f\" y=\"%.1f\" width=\"5\" height=\"6\" fill=\"#ffd77a\" opacity=\".85\"/>", wx, wy);
            }
        }
    }
}

static void towers(StrBuf *b, double x0, double x1, double hmin, double hmax, const Palette *p, double opacity) {
    double x = x0;
    sb_printf(b, "<g fill=\"%s\" opacity=\"%.2f\">", p->ink, opacity);
    while (x < x1) {
        double w = rnd_range(28, 62);
        double h = rnd_range(hmin, hmax);
        sb_printf(b, "<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"%.1f\"/>", x, 400 - h, w, h);
        if (rnd() < 0.3) {
            sb_printf(b, "<rect x=\"%.1f\" y=\"%.1f\" width=\"3\" height=\"22\"/>", x + w / 2, 400 - h - 22);
        }
        sb_puts(b, "</g>");
        windows_grid(b, x, 400 - h, w, h, p);
        sb_printf(b, "<g fill=\"%s\" opacity=\"%.2f\">", p->ink, opacity);
        x += w + rnd_range(2, 10);
    }
    sb_puts(b, "</g>");
}

static void onion_dome(StrBuf *b, double cx, double base, double r, double hgt) {
    sb_printf(b, "<path d=\"M%.1f %.1f C%.1f %.1f %.1f %.1f %.1f %.1f C%.1f %.1f %.1f %.1f %.1f %.1f Z\"/>"
                 "<rect x=\"%.1f\" y=\"%.1f\" width=\"2.5\" height=\"%.1f\"/>",
              cx - r, base,
              cx - r * 1.35, base - hgt * 0.55, cx - r * 0.25, base - hgt * 0.8, cx, base - hgt,
              cx + r * 0.25, base - hgt * 0.8, cx + r * 1.35, base - hgt * 0.55, cx + r, base,
              cx - 1.2, base - hgt - r * 0.5, r * 0.5);
}

static void taj_mahal(StrBuf *b, const Palette *p) {
    const double cx = 400;
    int i;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    sb_printf(b, "<rect x=\"%.0f\" y=\"370\" width=\"440\" height=\"30\"/>", cx - 220);
    sb_printf(b, "<path fill-rule=\"evenodd\" d=\"M%.0f 370 V282 H%.0f V370 Z "
                 "M%.0f 370 V318 A24 30 0 0 1 %.0f 318 V370 Z\"/>",
              cx - 120, cx + 120, cx - 24, cx + 24);
    sb_printf(b, "<rect x=\"%.0f\" y=\"262\" width=\"120\" height=\"22\"/>", cx - 60);
    onion_dome(b, cx, 264, 62, 118);
    onion_dome(b, cx - 92, 284, 20, 42);
    onion_dome(b, cx + 92, 284, 20, 42);
    for (i = -1; i <= 1; i += 2) {
        double mx = cx + i * 196;
        sb_printf(b, "<rect x=\"%.1f\" y=\"230\" width=\"12\" height=\"140\"/>"
                     "<rect x=\"%.1f\" y=\"262\" width=\"18\" height=\"4\"/><rect x=\"%.1f\" y=\"300\" width=\"18\" height=\"4\"/>",
                  mx - 6, mx - 9, mx - 9);
        onion_dome(b, mx, 232, 9, 22);
    }
    sb_puts(b, "</g>");
    /* reflecting pool */
    sb_printf(b, "<rect x=\"%.0f\" y=\"402\" width=\"36\" height=\"98\" fill=\"%s\" opacity=\".35\"/>",
              cx - 18, p->sun);
}

static void india_gate(StrBuf *b, const Palette *p) {
    const double cx = 400;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    sb_printf(b, "<path fill-rule=\"evenodd\" d=\"M%.0f 400 V200 H%.0f V400 Z M%.0f 400 V292 A42 48 0 0 1 %.0f 292 V400 Z\"/>",
              cx - 82, cx + 82, cx - 42, cx + 42);
    sb_printf(b, "<rect x=\"%.0f\" y=\"184\" width=\"196\" height=\"18\"/><rect x=\"%.0f\" y=\"166\" width=\"140\" height=\"20\"/>"
                 "<rect x=\"%.0f\" y=\"150\" width=\"84\" height=\"18\"/>",
              cx - 98, cx - 70, cx - 42);
    sb_printf(b, "<ellipse cx=\"%.0f\" cy=\"150\" rx=\"30\" ry=\"12\"/>", cx);
    sb_puts(b, "</g>");
    sb_printf(b, "<rect x=\"%.0f\" y=\"236\" width=\"110\" height=\"8\" fill=\"%s\" opacity=\".35\"/>", cx - 55, p->sun);
}

static void gateway(StrBuf *b, const Palette *p) {
    const double cx = 420;
    int i;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    sb_printf(b, "<path fill-rule=\"evenodd\" d=\"M%.0f 400 V246 H%.0f V400 Z M%.0f 400 V306 A36 44 0 0 1 %.0f 306 V400 Z\"/>",
              cx - 120, cx + 120, cx - 36, cx + 36);
    for (i = -1; i <= 1; i += 2) {
        double tx = cx + i * 104;
        sb_printf(b, "<rect x=\"%.0f\" y=\"206\" width=\"30\" height=\"44\"/>", tx - 15);
        onion_dome(b, tx, 208, 15, 34);
    }
    sb_printf(b, "<rect x=\"%.0f\" y=\"234\" width=\"170\" height=\"14\"/>", cx - 85);
    sb_puts(b, "</g>");
}

static void hawa_mahal(StrBuf *b, const Palette *p) {
    const double cx = 400;
    int tier;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    for (tier = 0; tier < 6; tier++) {
        double w = 330 - tier * 48;
        double y = 400 - (tier + 1) * 38;
        sb_printf(b, "<rect x=\"%.1f\" y=\"%.1f\" width=\"%.1f\" height=\"40\"/>", cx - w / 2, y, w);
        sb_printf(b, "<path d=\"M%.1f %.1f Q%.1f %.1f %.1f %.1f Z\"/>", cx - 16, y, cx, y - 20, cx + 16, y);
    }
    sb_puts(b, "</g>");
    for (tier = 0; tier < 6; tier++) {
        double w = 330 - tier * 48;
        double y = 400 - (tier + 1) * 38;
        double x;
        for (x = cx - w / 2 + 10; x < cx + w / 2 - 12; x += 20) {
            sb_printf(b, "<path d=\"M%.1f %.1f v-12 a5 5 0 0 1 10 0 v12 Z\" fill=\"%s\" opacity=\"%.2f\"/>",
                      x, y + 30, p->sun, p->night ? 0.75 : 0.35);
        }
    }
}

static void gopuram(StrBuf *b, const Palette *p) {
    const double cx = 400;
    int tier;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    for (tier = 0; tier < 8; tier++) {
        double w = 190 - tier * 18;
        double y = 400 - (tier + 1) * 30;
        sb_printf(b, "<path d=\"M%.1f %.1f L%.1f %.1f L%.1f %.1f L%.1f %.1f Z\"/>",
                  cx - w / 2, y + 30, cx - w / 2 + 6, y, cx + w / 2 - 6, y, cx + w / 2, y + 30);
    }
    sb_printf(b, "<rect x=\"%.0f\" y=\"132\" width=\"60\" height=\"30\" rx=\"14\"/>", cx - 30);
    sb_printf(b, "<rect x=\"%.0f\" y=\"116\" width=\"4\" height=\"18\"/><rect x=\"%.0f\" y=\"116\" width=\"4\" height=\"18\"/>"
                 "<rect x=\"%.0f\" y=\"116\" width=\"4\" height=\"18\"/>", cx - 20, cx - 2, cx + 16);
    sb_puts(b, "</g>");
}

static void howrah_bridge(StrBuf *b, const Palette *p) {
    int i;
    sb_printf(b, "<g stroke=\"%s\" stroke-width=\"5\" fill=\"none\">", p->ink);
    sb_puts(b, "<path d=\"M40 360 L230 360 L250 180 L270 360 L530 360 L550 180 L570 360 L760 360\"/>"
               "<path d=\"M250 180 Q400 300 550 180\"/><path d=\"M40 360 Q140 230 250 180\"/>"
               "<path d=\"M550 180 Q660 230 760 360\"/>");
    for (i = 0; i < 26; i++) {
        double x = 60 + i * 27;
        sb_printf(b, "<line x1=\"%.0f\" y1=\"360\" x2=\"%.0f\" y2=\"%.0f\" stroke-width=\"2\"/>",
                  x, x + 13, x < 250 ? 360 - (x - 40) * 0.85 : x > 550 ? 360 - (760 - x) * 0.85 : 252.0);
    }
    sb_puts(b, "</g>");
    sb_printf(b, "<rect x=\"30\" y=\"356\" width=\"740\" height=\"10\" fill=\"%s\"/>", p->ink);
}

static void charminar(StrBuf *b, const Palette *p) {
    const double cx = 400;
    int i;
    sb_printf(b, "<g fill=\"%s\">", p->ink);
    sb_printf(b, "<path fill-rule=\"evenodd\" d=\"M%.0f 400 V250 H%.0f V400 Z M%.0f 400 V322 A40 50 0 0 1 %.0f 322 V400 Z\"/>",
              cx - 120, cx + 120, cx - 40, cx + 40);
    sb_printf(b, "<rect x=\"%.0f\" y=\"228\" width=\"220\" height=\"24\"/><rect x=\"%.0f\" y=\"212\" width=\"180\" height=\"18\"/>",
              cx - 110, cx - 90);
    onion_dome(b, cx, 214, 26, 46);
    for (i = 0; i < 4; i++) {
        double mx = cx + (i < 2 ? -1 : 1) * (i % 2 ? 96 : 132);
        sb_printf(b, "<rect x=\"%.1f\" y=\"150\" width=\"18\" height=\"250\"/>"
                     "<rect x=\"%.1f\" y=\"205\" width=\"26\" height=\"5\"/><rect x=\"%.1f\" y=\"255\" width=\"26\" height=\"5\"/>",
                  mx - 9, mx - 13, mx - 13);
        onion_dome(b, mx, 152, 12, 30);
    }
    sb_puts(b, "</g>");
}

static void golden_temple(StrBuf *b, const Palette *p) {
    const double cx = 400;
    sb_printf(b, "<rect y=\"360\" width=\"800\" height=\"40\" fill=\"%s\" opacity=\".6\"/>", p->far);
    sb_printf(b, "<g fill=\"#e0a526\"><rect x=\"%.0f\" y=\"290\" width=\"180\" height=\"70\"/>"
                 "<rect x=\"%.0f\" y=\"262\" width=\"130\" height=\"30\"/>", cx - 90, cx - 65);
    onion_dome(b, cx, 264, 40, 76);
    onion_dome(b, cx - 78, 292, 9, 22);
    onion_dome(b, cx + 78, 292, 9, 22);
    sb_puts(b, "</g>");
    sb_printf(b, "<rect x=\"%.0f\" y=\"362\" width=\"180\" height=\"36\" fill=\"#e0a526\" opacity=\".35\"/>"
                 "<rect x=\"0\" y=\"356\" width=\"%.0f\" height=\"8\" fill=\"%s\"/><rect x=\"%.0f\" y=\"356\" width=\"%.0f\" "
                 "height=\"8\" fill=\"%s\"/>", cx - 90, cx - 90, p->ink, cx + 90, 800 - cx - 90, p->ink);
}

static void bengaluru(StrBuf *b, const Palette *p) {
    int i;
    towers(b, 150, 650, 110, 240, p, 1.0);
    sb_printf(b, "<g fill=\"%s\">", p->ground);
    for (i = 0; i < 14; i++) {
        double x = 20 + i * 57 + rnd_range(-8, 8);
        double r = rnd_range(18, 34);
        sb_printf(b, "<circle cx=\"%.1f\" cy=\"%.1f\" r=\"%.1f\"/><rect x=\"%.1f\" y=\"%.1f\" width=\"5\" height=\"30\"/>",
                  x, 392 - r, r, x - 2.5, 392 - r);
    }
    sb_puts(b, "</g>");
}

static void sea(StrBuf *b, const Palette *p) {
    int i;
    sb_printf(b, "<rect y=\"360\" width=\"800\" height=\"40\" fill=\"%s\" opacity=\".55\"/>", p->far);
    sb_printf(b, "<g stroke=\"%s\" stroke-width=\"2\" opacity=\".5\" fill=\"none\">", p->sun);
    for (i = 0; i < 10; i++) {
        double x = rnd_range(0, 760);
        double y = rnd_range(368, 395);
        sb_printf(b, "<path d=\"M%.1f %.1f q10 -5 20 0 t20 0\"/>", x, y);
    }
    sb_puts(b, "</g>");
}

/* Sky details behind every landmark: long thin cloud bars, a haze line on
   the horizon and, by day, a few birds */
static void city_sky(StrBuf *b, const Palette *p) {
    int i;
    sb_printf(b, "<g fill=\"%s\" opacity=\"%.2f\">", p->night ? "#8fa0e0" : "#ffffff", p->night ? 0.10 : 0.26);
    for (i = 0; i < 5; i++) {
        double x = rnd_range(-60, 640);
        double y = rnd_range(40, 250);
        double w = rnd_range(120, 300);
        sb_printf(b, "<rect x=\"%.0f\" y=\"%.0f\" width=\"%.0f\" height=\"7\" rx=\"3.5\"/>"
                     "<rect x=\"%.0f\" y=\"%.0f\" width=\"%.0f\" height=\"5\" rx=\"2.5\"/>",
                  x, y, w, x + w * 0.22, y + 11, w * 0.6);
    }
    sb_puts(b, "</g>");
    sb_printf(b, "<rect y=\"300\" width=\"800\" height=\"100\" fill=\"url(#hz)\"/>");
    if (!p->night) {
        birds(b, rnd_range(90, 520), rnd_range(70, 150), 5, 6, p->ink, 0.55);
    }
}

static void art_city(StrBuf *b, const char *slug) {
    unsigned long h = hash_str(slug);
    const Palette *p;
    int pi;

    /* Some cities get a fixed mood, the rest are picked from the name */
    if (strcmp(slug, "agra") == 0) pi = 0;
    else if (strcmp(slug, "new-delhi") == 0) pi = 2;
    else if (strcmp(slug, "mumbai-central") == 0) pi = 3;
    else if (strcmp(slug, "jaipur") == 0) pi = 4;
    else if (strcmp(slug, "bengaluru") == 0) pi = 1;
    else if (strcmp(slug, "chennai-central") == 0) pi = 0;
    else if (strcmp(slug, "howrah") == 0) pi = 2;
    else if (strcmp(slug, "hyderabad") == 0) pi = 0;
    else if (strcmp(slug, "amritsar") == 0) pi = 3;
    else pi = (int)(h % 5);
    p = &PALETTES[pi];
    rnd_seed(h);

    SVG_OPEN(b, 800, 500);
    sb_printf(b, "<defs><linearGradient id=\"s\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
                 "<stop offset=\"0\" stop-color=\"%s\"/><stop offset=\".6\" stop-color=\"%s\"/>"
                 "<stop offset=\"1\" stop-color=\"%s\"/></linearGradient>"
                 "<radialGradient id=\"glow\" cx=\".5\" cy=\".5\" r=\".5\">"
                 "<stop offset=\"0\" stop-color=\"%s\" stop-opacity=\".7\"/>"
                 "<stop offset=\"1\" stop-color=\"%s\" stop-opacity=\"0\"/></radialGradient>"
                 "<linearGradient id=\"hz\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
                 "<stop offset=\"0\" stop-color=\"%s\" stop-opacity=\"0\"/>"
                 "<stop offset=\"1\" stop-color=\"%s\" stop-opacity=\".5\"/></linearGradient></defs>",
              p->top, p->mid, p->low, p->sun, p->sun, p->low, p->low);
    sb_puts(b, "<rect width=\"800\" height=\"500\" fill=\"url(#s)\"/>");
    if (p->night) {
        stars(b, 800, 330, 120);
    }
    {
        double sx = rnd_range(140, 660);
        double sy = rnd_range(90, 170);
        sb_printf(b, "<circle cx=\"%.0f\" cy=\"%.0f\" r=\"120\" fill=\"url(#glow)\"/>"
                     "<circle cx=\"%.0f\" cy=\"%.0f\" r=\"%d\" fill=\"%s\" opacity=\".95\"/>",
                  sx, sy, sx, sy, p->night ? 26 : 38, p->sun);
    }
    city_sky(b, p);
    hills(b, 800, 500, 360, 60, 6, p->far);

    if (strcmp(slug, "agra") == 0) taj_mahal(b, p);
    else if (strcmp(slug, "new-delhi") == 0) { towers(b, 0, 800, 40, 120, p, 0.35); india_gate(b, p); }
    else if (strcmp(slug, "mumbai-central") == 0) { towers(b, 0, 800, 90, 230, p, 0.55); sea(b, p); gateway(b, p); }
    else if (strcmp(slug, "jaipur") == 0) hawa_mahal(b, p);
    else if (strcmp(slug, "chennai-central") == 0) { sea(b, p); gopuram(b, p); }
    else if (strcmp(slug, "howrah") == 0) { sea(b, p); howrah_bridge(b, p); }
    else if (strcmp(slug, "bengaluru") == 0) bengaluru(b, p);
    else if (strcmp(slug, "hyderabad") == 0) { towers(b, 0, 800, 50, 140, p, 0.35); charminar(b, p); }
    else if (strcmp(slug, "amritsar") == 0) golden_temple(b, p);
    else { towers(b, 60, 740, 60, 200, p, 0.9); }

    ground_and_track(b, p);
    sb_puts(b, "</svg>");
}

/* ------------------------------------------------------------------ */
/* App logo: the front of a modern train on a blue tile                */
/* ------------------------------------------------------------------ */

/*
 * Square mark used for the browser tab and next to the site name. It is
 * kept to a few bold shapes so it still reads at 16 pixels: white body,
 * dark windscreen, saffron band, two headlamps and the rails ahead.
 */
void art_logo(StrBuf *b) {
    sb_puts(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\"><defs>"
        "<linearGradient id=\"lgb\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#4a93ff\"/><stop offset=\"1\" stop-color=\"#1d5fd6\"/></linearGradient>"
        "<linearGradient id=\"lgw\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">"
        "<stop offset=\"0\" stop-color=\"#6f93c4\"/><stop offset=\"1\" stop-color=\"#0c1a33\"/></linearGradient></defs>"
        "<rect width=\"64\" height=\"64\" rx=\"8\" fill=\"url(#lgb)\"/>"
        /* rails running towards the viewer, with two sleepers */
        "<path d=\"M25 49 L15 61 M39 49 L49 61\" stroke=\"#fff\" stroke-width=\"3.2\" stroke-linecap=\"round\"/>"
        "<path d=\"M20.5 55.5 H43.5\" stroke=\"#fff\" stroke-width=\"2.6\" stroke-linecap=\"round\" opacity=\".7\"/>"
        /* body shell */
        "<path d=\"M16 43 V24 C16 12 23 7 32 7 C41 7 48 12 48 24 V43 C48 47.5 45 50 41 50 H23 C19 50 16 47.5 16 43 Z\" "
        "fill=\"#fff\"/>"
        /* windscreen */
        "<path d=\"M21 28 V23.5 C21 16 26 12.5 32 12.5 C38 12.5 43 16 43 23.5 V28 Q43 31 40 31 H24 Q21 31 21 28 Z\" "
        "fill=\"url(#lgw)\"/>"
        "<path d=\"M25 27 L29 16.5\" stroke=\"#fff\" stroke-width=\"2\" stroke-linecap=\"round\" opacity=\".35\"/>"
        /* saffron band and headlamps */
        "<rect x=\"16\" y=\"34\" width=\"32\" height=\"5\" fill=\"#f47216\"/>"
        "<circle cx=\"23.5\" cy=\"44.3\" r=\"2.6\" fill=\"#ffc93c\"/><circle cx=\"40.5\" cy=\"44.3\" r=\"2.6\" fill=\"#ffc93c\"/>"
        "<rect x=\"28.5\" y=\"42.8\" width=\"7\" height=\"3\" rx=\"1.5\" fill=\"#c7d0dc\"/>"
        "</svg>");
}

/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Happy customer (after booking) and "no data" scenes - animated SVG  */
/* ------------------------------------------------------------------ */

static void art_happy(StrBuf *b) {
    int i;
    static const char *col[] = {"#f25c19", "#2f7bf6", "#12a150", "#f5b301", "#8a5cf6", "#e5484d"};
    sb_puts(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 400 300\"><style>"
        ".fl{animation:fl 3.2s ease-in infinite}@keyframes fl{0%{transform:translateY(-30px) rotate(0);opacity:0}"
        "12%{opacity:1}100%{transform:translateY(300px) rotate(540deg);opacity:0}}"
        ".bn{animation:bn 1.3s ease-in-out infinite;transform-box:fill-box;transform-origin:50% 100%}"
        "@keyframes bn{50%{transform:translateY(-12px)}}"
        ".ar{animation:wv 1s ease-in-out infinite;transform-box:fill-box;transform-origin:50% 100%}"
        "@keyframes wv{50%{transform:rotate(-14deg)}}"
        ".tk{animation:tk 2.2s ease-in-out infinite;transform-box:fill-box;transform-origin:50% 50%}"
        "@keyframes tk{50%{transform:rotate(6deg) translateY(-5px)}}"
        ".st{animation:st 1.6s ease-in-out infinite;transform-box:fill-box;transform-origin:50% 50%}"
        "@keyframes st{50%{transform:scale(1.4);opacity:.5}}"
        "@media(prefers-reduced-motion:reduce){*{animation:none!important}}</style>"
        "<ellipse cx=\"200\" cy=\"272\" rx=\"130\" ry=\"14\" fill=\"#0c1222\" opacity=\".08\"/>"
        "<circle cx=\"200\" cy=\"150\" r=\"112\" fill=\"#e8f0ff\"/>");
    /* confetti */
    for (i = 0; i < 18; i++) {
        double x = 24 + i * 20.5;
        sb_printf(b, "<rect class=\"fl\" x=\"%.1f\" y=\"0\" width=\"%d\" height=\"%d\" fill=\"%s\" style=\"animation-delay:%.2fs;"
                     "animation-duration:%.1fs\"/>", x, 6 + i % 3 * 2, 10 + i % 4 * 2, col[i % 6], (i * 0.37) - 3.0 > 0 ? (i * 0.37) - 3.0 : i * 0.19,
                  2.6 + (i % 5) * 0.35);
    }
    sb_puts(b, "<g class=\"bn\">"
        /* legs and shoes */
        "<rect x=\"180\" y=\"200\" width=\"16\" height=\"62\" rx=\"7\" fill=\"#28303f\"/><rect x=\"204\" y=\"200\" width=\"16\" height=\"62\" rx=\"7\" fill=\"#28303f\"/>"
        "<ellipse cx=\"184\" cy=\"264\" rx=\"15\" ry=\"7\" fill=\"#0c1222\"/><ellipse cx=\"216\" cy=\"264\" rx=\"15\" ry=\"7\" fill=\"#0c1222\"/>"
        /* body */
        "<path d=\"M168 128c0-14 10-22 32-22s32 8 32 22v80h-64z\" fill=\"#2f7bf6\"/>"
        "<path d=\"M185 106l15 22 15-22z\" fill=\"#fff\"/>"
        /* left arm holding the shopping bag */
        "<path d=\"M170 132c-16 12-24 32-18 50\" stroke=\"#2f7bf6\" stroke-width=\"15\" stroke-linecap=\"round\" fill=\"none\"/>"
        "<circle cx=\"152\" cy=\"184\" r=\"8\" fill=\"#f1c7a1\"/>"
        "<path d=\"M126 186h46l-4 44h-38z\" fill=\"#f25c19\"/><path d=\"M138 186c0-14 22-14 22 0\" stroke=\"#a83a07\" stroke-width=\"4\" fill=\"none\"/>"
        "<rect x=\"140\" y=\"200\" width=\"18\" height=\"6\" fill=\"#fff\" opacity=\".8\"/>"
        /* head */
        "<circle cx=\"200\" cy=\"82\" r=\"26\" fill=\"#f1c7a1\"/>"
        "<path d=\"M173 78c0-22 14-30 28-30s27 8 27 30c-8-12-18-16-28-16s-18 4-27 16z\" fill=\"#1b1f2a\"/>"
        "<circle cx=\"190\" cy=\"84\" r=\"3\" fill=\"#1b1f2a\"/><circle cx=\"210\" cy=\"84\" r=\"3\" fill=\"#1b1f2a\"/>"
        "<path d=\"M189 94q11 12 22 0\" stroke=\"#a83a07\" stroke-width=\"3.5\" stroke-linecap=\"round\" fill=\"none\"/>"
        "<circle cx=\"184\" cy=\"93\" r=\"5\" fill=\"#ff8f70\" opacity=\".5\"/><circle cx=\"216\" cy=\"93\" r=\"5\" fill=\"#ff8f70\" opacity=\".5\"/>"
        "</g>"
        /* waving right arm with the ticket */
        "<g class=\"ar\"><path d=\"M230 132c18-10 30-30 28-52\" stroke=\"#2f7bf6\" stroke-width=\"15\" stroke-linecap=\"round\" fill=\"none\"/>"
        "<circle cx=\"258\" cy=\"76\" r=\"8\" fill=\"#f1c7a1\"/></g>"
        "<g class=\"tk\"><rect x=\"246\" y=\"36\" width=\"58\" height=\"34\" rx=\"4\" fill=\"#fff\" stroke=\"#2f7bf6\" stroke-width=\"2.5\"/>"
        "<rect x=\"246\" y=\"36\" width=\"58\" height=\"10\" fill=\"#2f7bf6\"/><rect x=\"252\" y=\"52\" width=\"28\" height=\"4\" fill=\"#0c1222\"/>"
        "<rect x=\"252\" y=\"60\" width=\"18\" height=\"3\" fill=\"#9aa4b5\"/><circle cx=\"294\" cy=\"58\" r=\"4\" fill=\"#12a150\"/></g>"
        /* sparkles */
        "<path class=\"st\" d=\"M96 70l4 10 10 4-10 4-4 10-4-10-10-4 10-4z\" fill=\"#f5b301\"/>"
        "<path class=\"st\" style=\"animation-delay:.5s\" d=\"M312 150l3 8 8 3-8 3-3 8-3-8-8-3 8-3z\" fill=\"#f25c19\"/>"
        "<path class=\"st\" style=\"animation-delay:1s\" d=\"M84 170l3 7 7 3-7 3-3 7-3-7-7-3 7-3z\" fill=\"#2f7bf6\"/></svg>");
}

static void art_nodata(StrBuf *b) {
    sb_puts(b, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 400 260\"><style>"
        ".mg{animation:mg 3.4s ease-in-out infinite;transform-box:fill-box;transform-origin:50% 50%}"
        "@keyframes mg{0%,100%{transform:translate(0,0) rotate(0)}25%{transform:translate(-46px,6px) rotate(-8deg)}"
        "75%{transform:translate(40px,-8px) rotate(8deg)}}"
        ".dt{animation:dt 1.4s ease-in-out infinite}@keyframes dt{0%,100%{opacity:.2}50%{opacity:1}}"
        ".zz{animation:zz 2.8s ease-in-out infinite}@keyframes zz{0%{transform:translate(0,0);opacity:0}30%{opacity:1}100%{transform:translate(18px,-34px);opacity:0}}"
        "@media(prefers-reduced-motion:reduce){*{animation:none!important}}</style>"
        "<ellipse cx=\"200\" cy=\"228\" rx=\"140\" ry=\"12\" fill=\"#0c1222\" opacity=\".07\"/>"
        "<rect x=\"96\" y=\"96\" width=\"208\" height=\"124\" rx=\"6\" fill=\"#fff\" stroke=\"#cfd8e8\" stroke-width=\"3\"/>"
        "<rect x=\"96\" y=\"96\" width=\"208\" height=\"28\" rx=\"6\" fill=\"#e8f0ff\"/>"
        "<circle cx=\"114\" cy=\"110\" r=\"4.5\" fill=\"#f25c19\"/><circle cx=\"130\" cy=\"110\" r=\"4.5\" fill=\"#f5b301\"/><circle cx=\"146\" cy=\"110\" r=\"4.5\" fill=\"#12a150\"/>"
        "<rect x=\"116\" y=\"142\" width=\"110\" height=\"8\" rx=\"4\" fill=\"#e3e8f2\"/><rect x=\"116\" y=\"160\" width=\"150\" height=\"8\" rx=\"4\" fill=\"#e3e8f2\"/>"
        "<rect x=\"116\" y=\"178\" width=\"80\" height=\"8\" rx=\"4\" fill=\"#e3e8f2\"/>"
        "<circle class=\"dt\" cx=\"236\" cy=\"205\" r=\"4\" fill=\"#2f7bf6\"/><circle class=\"dt\" style=\"animation-delay:.25s\" cx=\"250\" cy=\"205\" r=\"4\" fill=\"#2f7bf6\"/>"
        "<circle class=\"dt\" style=\"animation-delay:.5s\" cx=\"264\" cy=\"205\" r=\"4\" fill=\"#2f7bf6\"/>"
        "<g class=\"mg\"><circle cx=\"200\" cy=\"150\" r=\"34\" fill=\"#2f7bf6\" fill-opacity=\".08\" stroke=\"#0c1222\" stroke-width=\"7\"/>"
        "<path d=\"M224 176l30 32\" stroke=\"#0c1222\" stroke-width=\"11\" stroke-linecap=\"round\"/>"
        "<path d=\"M186 160q14-10 28 0\" stroke=\"#0c1222\" stroke-width=\"4\" stroke-linecap=\"round\" fill=\"none\"/>"
        "<circle cx=\"188\" cy=\"142\" r=\"4\" fill=\"#0c1222\"/><circle cx=\"212\" cy=\"142\" r=\"4\" fill=\"#0c1222\"/></g>"
        "<text class=\"zz\" x=\"282\" y=\"92\" font-family=\"Georgia,serif\" font-size=\"26\" fill=\"#2f7bf6\">?</text>"
        "<text class=\"zz\" style=\"animation-delay:1.4s\" x=\"108\" y=\"86\" font-family=\"Georgia,serif\" font-size=\"22\" fill=\"#f25c19\">?</text></svg>");
}

int art_render(const char *name, StrBuf *b) {
    if (strcmp(name, "sky") == 0)    { art_sky(b);    return 1; }
    if (strcmp(name, "clouds") == 0) { art_clouds(b); return 1; }
    if (strcmp(name, "night") == 0)  { art_night(b);  return 1; }
    if (strcmp(name, "tear") == 0)   { art_tear(b);   return 1; }
    if (strcmp(name, "train") == 0)  { art_train(b);  return 1; }
    if (strcmp(name, "logo") == 0)   { art_logo(b);   return 1; }
    if (strcmp(name, "happy") == 0)  { art_happy(b);  return 1; }
    if (strcmp(name, "nodata") == 0) { art_nodata(b); return 1; }
    if (strncmp(name, "city-", 5) == 0 && name[5] != '\0' && strlen(name) < 40) {
        char slug[40];
        art_slug(name + 5, slug, sizeof(slug));
        if (slug[0] == '\0') {
            return 0;
        }
        art_city(b, slug);
        return 1;
    }
    return 0;
}
