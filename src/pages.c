/*
 * pages.c - Router and every page of the RailTkt website, generated in C.
 *
 *   GET  /                 home + search form
 *   GET  /search           trains between two stations on a date
 *   GET  /trains           full timetable
 *   GET  /book             passenger form           (login required)
 *   POST /book             review -> confirm booking (login required)
 *   GET  /ticket           e-ticket / boarding pass  (owner or admin)
 *   GET  /pnr              public PNR status
 *   GET  /mybookings       the user's tickets
 *   GET  /cancel, POST     cancel some or all passengers
 *   GET  /login, POST      sign in
 *   GET  /register, POST   create account
 *   POST /logout           sign out
 *   GET  /account, POST    change password
 *   GET  /admin            dashboard            (admin only)
 *   GET  /admin/train, POST add a train         (admin only)
 *   POST /admin/toggle     enable/disable train (admin only)
 *   GET  /admin/chart      reservation chart    (admin only)
 */
#include "pages.h"
#include "auth.h"
#include "rail.h"
#include "store.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RUPEE "\xE2\x82\xB9"
#define ARROW "\xE2\x86\x92"
#define DOT   " \xC2\xB7 "

/* Shorthands for writing into the response body */
#define S(s)      sb_puts(&res->body, (s))
#define E(s)      sb_esc(&res->body, (s))
#define P(...)    sb_printf(&res->body, __VA_ARGS__)

/* ================================================================== */
/* Small helpers                                                       */
/* ================================================================== */

static int is_get(const Request *r)  { return strcmp(r->method, "GET") == 0 || strcmp(r->method, "HEAD") == 0; }
static int is_post(const Request *r) { return strcmp(r->method, "POST") == 0; }

static int qget(const Request *r, const char *k, char *o, size_t n) {
    int ok = form_get(r->query, k, o, n);
    str_trim(o);
    return ok;
}

static int fget(const Request *r, const char *k, char *o, size_t n) {
    int ok = form_get(r->body, k, o, n);
    str_trim(o);
    return ok;
}

static const User *me(App *a, const Request *r) {
    return r->user >= 0 ? &a->users[r->user] : NULL;
}

static int is_admin(App *a, const Request *r) {
    const User *u = me(a, r);
    return u != NULL && u->is_admin;
}

static void redirect(Response *res, const char *loc) {
    res->status = 303;
    str_copy(res->location, sizeof(res->location), loc);
}

/* Only allow redirects to our own pages */
static const char *safe_next(const char *n) {
    if (n == NULL || n[0] != '/' || n[1] == '/' || n[1] == '\\' ||
        strchr(n, '\\') != NULL || str_has_ctrl(n)) {
        return "/";
    }
    return n;
}

static void fmt_duration(int mins, char *out, size_t n) {
    snprintf(out, n, "%dh %02dm", mins / 60, mins % 60);
}

static void arrival_date(const Train *t, const char *date, char *out) {
    int d = 0;
    int a = 0;
    time_parse_hhmm(t->dep, &d);
    time_parse_hhmm(t->arr, &a);
    date_add_days(date, a <= d ? 1 : 0, out);
}

static const char *gender_name(char g) {
    return g == 'M' ? "Male" : g == 'F' ? "Female" : "Other";
}

/* "CNF S1 / 14 / UB", "WL 3" or "CANCELLED" plus CSS kind */
static const char *status_str(const char *cls, int st, int no, char *out, size_t n) {
    if (st == PAX_CNF) {
        char seat[40];
        seat_label(cls, no, seat, sizeof(seat));
        snprintf(out, n, "CNF %s", seat);
        return "ok";
    }
    if (st == PAX_WL) {
        snprintf(out, n, "WL %d", no);
        return "wl";
    }
    snprintf(out, n, "CANCELLED");
    return "bad";
}

static void booking_summary(const Booking *b, char *out, size_t n, const char **kind) {
    int cnf = 0;
    int wl = 0;
    int i;
    for (i = 0; i < b->npax; i++) {
        if (b->pax[i].status == PAX_CNF) cnf++;
        if (b->pax[i].status == PAX_WL) wl++;
    }
    if (cnf == 0 && wl == 0) {
        snprintf(out, n, "Cancelled");
        *kind = "bad";
    } else if (wl == 0) {
        snprintf(out, n, "%d Confirmed", cnf);
        *kind = "ok";
    } else if (cnf == 0) {
        snprintf(out, n, "%d Waitlisted", wl);
        *kind = "wl";
    } else {
        snprintf(out, n, "%d CNF, %d WL", cnf, wl);
        *kind = "wl";
    }
}

/* Availability label for one class on one date */
static int availability(App *a, const Train *t, int ci, const char *date,
                        char *out, size_t n, const char **kind) {
    int fs = rail_free_seats(a, t, ci, date);
    int wl = rail_wl_count(a, t, ci, date);
    if (fs > 0) {
        snprintf(out, n, "AVAILABLE %d", fs);
        *kind = "ok";
        return 1;
    }
    if (wl < WL_LIMIT) {
        snprintf(out, n, "WL %d", wl + 1);
        *kind = "wl";
        return 1;
    }
    snprintf(out, n, "REGRET");
    *kind = "bad";
    return 0;
}

static int cmp_str(const void *x, const void *y) {
    return strcmp(*(const char *const *)x, *(const char *const *)y);
}

static int collect_stations(App *a, const char **list, int max) {
    int n = 0;
    int i;
    int k;
    for (i = 0; i < a->ntrains; i++) {
        const char *names[2];
        int j;
        if (!a->trains[i].active) {
            continue;
        }
        names[0] = a->trains[i].from;
        names[1] = a->trains[i].to;
        for (j = 0; j < 2; j++) {
            int seen = 0;
            for (k = 0; k < n; k++) {
                if (str_ieq(list[k], names[j])) {
                    seen = 1;
                    break;
                }
            }
            if (!seen && n < max) {
                list[n++] = names[j];
            }
        }
    }
    qsort((void *)list, (size_t)n, sizeof(list[0]), cmp_str);
    return n;
}

/* ================================================================== */
/* Layout                                                              */
/* ================================================================== */

static void nav_link(Response *res, const Request *req, const char *href, const char *text) {
    int on = strcmp(req->path, href) == 0 ||
             (strcmp(href, "/") != 0 && strncmp(req->path, href, strlen(href)) == 0);
    P("<a href=\"%s\"%s>%s</a>", href, on ? " class=\"on\"" : "", text);
}

static void page_head(App *a, Request *req, Response *res, const char *title) {
    const User *u = me(a, req);

    S("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
      "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>");
    E(title);
    S(" " DOT " " APP_NAME "</title><style>");
    emit_style(&res->body);
    S("</style></head><body><header class=\"top\"><div class=\"wrap\">"
      "<a class=\"brand\" href=\"/\"><span class=\"logo\"><svg width=\"20\" height=\"20\" viewBox=\"0 0 24 24\" "
      "fill=\"none\" stroke=\"#fff\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">"
      "<rect x=\"5\" y=\"3\" width=\"14\" height=\"14\" rx=\"4\"/><path d=\"M5 10h14M9 21l-2-4M15 21l2-4\"/>"
      "<circle cx=\"9\" cy=\"14\" r=\".6\" fill=\"#fff\"/><circle cx=\"15\" cy=\"14\" r=\".6\" fill=\"#fff\"/>"
      "</svg></span><span>Rail<b>Tkt</b></span></a>"
      "<nav class=\"main\">");
    nav_link(res, req, "/", "Book");
    nav_link(res, req, "/trains", "Trains");
    nav_link(res, req, "/pnr", "PNR Status");
    if (u != NULL) {
        nav_link(res, req, "/mybookings", "My Trips");
    }
    if (u != NULL && u->is_admin) {
        nav_link(res, req, "/admin", "Admin");
    }
    S("</nav><div class=\"who\">");
    if (u != NULL) {
        P("<a class=\"avatar\" href=\"/account\" title=\"Account\">%c</a>",
          toupper((unsigned char)u->fullname[0]));
        S("<form method=\"post\" action=\"/logout\"><button class=\"btn ghost sm\">Log out</button></form>");
    } else {
        S("<a class=\"btn ghost sm\" href=\"/login\">Log in</a>"
          "<a class=\"btn sm\" href=\"/register\">Sign up</a>");
    }
    S("</div></div></header>");
}

static void flash(Request *req, Response *res) {
    char m[24];
    const char *text = NULL;
    if (!qget(req, "msg", m, sizeof(m))) {
        return;
    }
    if (strcmp(m, "booked") == 0)        text = "Booking successful! Your e-ticket is ready below.";
    else if (strcmp(m, "cancelled") == 0) text = "Cancellation done. The refund goes back to your original payment method.";
    else if (strcmp(m, "welcome") == 0)  text = "Your account is ready. Welcome aboard!";
    else if (strcmp(m, "hello") == 0)    text = "Logged in successfully.";
    else if (strcmp(m, "bye") == 0)      text = "You have been logged out.";
    else if (strcmp(m, "pw") == 0)       text = "Your password has been changed.";
    else if (strcmp(m, "train") == 0)    text = "Train added to the timetable.";
    else if (strcmp(m, "toggled") == 0)  text = "Train status updated.";
    if (text != NULL) {
        P("<div class=\"alert info\">%s</div>", text);
    }
}

static void page_open(App *a, Request *req, Response *res, const char *title) {
    page_head(a, req, res, title);
    S("<main><div class=\"wrap\">");
    flash(req, res);
}

static void page_close(Response *res) {
    S("</div></main><footer><div class=\"wrap spread\"><span><b>" APP_NAME "</b>" DOT
      "Railway ticket booking written entirely in C99 " DOT
      "sockets, linked lists &amp; a FIFO waiting queue.</span>"
      "<span>No JavaScript" DOT "No frameworks" DOT "No database</span></div></footer></body></html>");
}

static void alert_bad(Response *res, const char *msg) {
    S("<div class=\"alert bad\">");
    E(msg);
    S("</div>");
}

static void error_page(App *a, Request *req, Response *res, int status,
                       const char *title, const char *msg) {
    res->status = status;
    page_open(a, req, res, title);
    S("<div class=\"card narrow\" style=\"text-align:center;padding:40px\">"
      "<div style=\"font-size:52px\">&#128650;</div><h1 class=\"pg\">");
    E(title);
    S("</h1><p class=\"sub\">");
    E(msg);
    S("</p><a class=\"btn\" href=\"/\">Back to home</a></div>");
    page_close(res);
}

/* Redirect anonymous visitors to the login page and come back afterwards */
static int need_login(App *a, Request *req, Response *res) {
    StrBuf url;
    StrBuf here;
    (void)a;
    if (req->user >= 0) {
        return 1;
    }
    sb_init(&here, 256);
    sb_puts(&here, req->path);
    if (req->query[0] != '\0' && is_get(req)) {
        sb_puts(&here, "?");
        sb_puts(&here, req->query);
    }
    sb_init(&url, 512);
    sb_puts(&url, "/login?next=");
    sb_url(&url, is_get(req) ? here.data : "/");
    redirect(res, url.error ? "/login" : url.data);
    sb_free(&url);
    sb_free(&here);
    return 0;
}

static int need_admin(App *a, Request *req, Response *res) {
    if (!need_login(a, req, res)) {
        return 0;
    }
    if (!is_admin(a, req)) {
        error_page(a, req, res, 403, "Admins only", "This page is only for station masters (admin accounts).");
        return 0;
    }
    return 1;
}

/* ================================================================== */
/* Reusable blocks                                                     */
/* ================================================================== */

static void days_block(Response *res, const char *days) {
    static const char *L = "MTWTFSS";
    int i;
    S("<div class=\"days\" title=\"Running days (Mon to Sun)\">");
    for (i = 0; i < 7; i++) {
        P("<span%s>%c</span>", days[i] == '1' ? " class=\"on\"" : "", L[i]);
    }
    S("</div>");
}

static void route_block(Response *res, const Train *t, const char *date) {
    char dur[24];
    char arr_date[11];
    char pretty[32];
    fmt_duration(journey_minutes(t), dur, sizeof(dur));
    S("<div class=\"route\"><div><div class=\"t\">");
    E(t->dep);
    S("</div><div class=\"muted\">");
    E(t->from);
    S("</div></div>");
    P("<div class=\"line\"><span>%s" DOT "%d km</span></div>", dur, t->distance);
    S("<div class=\"r\"><div class=\"t\">");
    E(t->arr);
    S("</div><div class=\"muted\">");
    E(t->to);
    if (date != NULL) {
        arrival_date(t, date, arr_date);
        if (strcmp(arr_date, date) != 0) {
            date_pretty(arr_date, pretty, sizeof(pretty));
            P(" (%s)", pretty);
        }
    }
    S("</div></div></div>");
}

static void station_select(App *a, Response *res, const char *name, const char *sel) {
    const char *list[MAX_TRAINS * 2];
    int n = collect_stations(a, list, MAX_TRAINS * 2);
    int i;
    P("<select name=\"%s\" required><option value=\"\">Select station</option>", name);
    for (i = 0; i < n; i++) {
        S("<option");
        if (sel != NULL && str_ieq(sel, list[i])) {
            S(" selected");
        }
        S(">");
        E(list[i]);
        S("</option>");
    }
    S("</select>");
}

static void search_form(App *a, Response *res, const char *from, const char *to,
                        const char *date, const char *cls) {
    char today[11];
    char maxd[11];
    static const char *codes[] = {"1A", "2A", "3A", "SL", "CC", "2S"};
    int i;

    date_today(today);
    date_add_days(today, BOOKING_WINDOW_DAYS, maxd);
    S("<form method=\"get\" action=\"/search\" class=\"grid\">");
    S("<div><label>From</label>");
    station_select(a, res, "from", from);
    S("</div><div><label>To</label>");
    station_select(a, res, "to", to);
    P("</div><div><label>Journey date</label><input type=\"date\" name=\"date\" required "
      "min=\"%s\" max=\"%s\" value=\"", today, maxd);
    E(date);
    S("\"></div><div><label>Class</label><select name=\"cls\"><option value=\"\">All classes</option>");
    for (i = 0; i < 6; i++) {
        P("<option value=\"%s\"%s>%s</option>", codes[i],
          (cls != NULL && strcmp(cls, codes[i]) == 0) ? " selected" : "", class_label(codes[i]));
    }
    S("</select></div><div><button class=\"btn block\">Search trains</button></div></form>");
}

/* Coloured map of every berth in a class: free, taken, or yours */
static void seat_map(App *a, Response *res, const Train *t, int ci, const char *date,
                     const Booking *mine) {
    int seats = t->cls[ci].seats;
    char *occ;
    Inventory *iv = rail_inventory(a, t->number, date, t->cls[ci].code, 0);
    SeatNode *n;
    int i;
    int shown = seats > 120 ? 120 : seats;

    occ = (char *)calloc((size_t)seats + 1, 1);
    if (occ == NULL) {
        return;
    }
    for (n = iv ? iv->confirmed : NULL; n != NULL; n = n->next) {
        int s = n->bk->pax[n->pi].seat;
        if (s >= 1 && s <= seats) {
            occ[s] = (mine != NULL && n->bk == mine) ? 2 : 1;
        }
    }
    S("<div class=\"legend\"><span>Available</span><span class=\"x\">Booked</span>");
    if (mine != NULL) {
        S("<span class=\"me\">Your berth</span>");
    }
    S("</div><div class=\"seatmap\">");
    for (i = 1; i <= shown; i++) {
        char lbl[40];
        seat_label(t->cls[ci].code, i, lbl, sizeof(lbl));
        P("<div class=\"seat%s\" title=\"%s\">%d</div>",
          occ[i] == 2 ? " me" : occ[i] == 1 ? " x" : "", lbl, i);
        if ((i - 1) % 8 == 3) {
            S("<i class=\"aisle\"></i>");     /* aisle between the 4+4 berths */
        }
    }
    S("</div>");
    if (shown < seats) {
        P("<p class=\"muted\">Showing the first %d of %d berths.</p>", shown, seats);
    }
    free(occ);
}

static void train_card(App *a, Response *res, const Train *t, const char *date, const char *cls_filter) {
    int ci;
    int departed = hours_until(date, t->dep) <= 0;

    S("<div class=\"card\"><div class=\"tc-top\"><div><span class=\"tname\">");
    E(t->name);
    P("</span><span class=\"tno\">#%s</span></div>", t->number);
    days_block(res, t->days);
    S("</div>");
    route_block(res, t, date);
    S("<div class=\"classes\">");
    for (ci = 0; ci < t->ncls; ci++) {
        char txt[32];
        const char *kind;
        int ok;
        if (cls_filter != NULL && cls_filter[0] != '\0' && strcmp(cls_filter, t->cls[ci].code) != 0) {
            continue;
        }
        ok = availability(a, t, ci, date, txt, sizeof(txt), &kind);
        P("<div class=\"cls\"><div class=\"c\">%s</div>", class_label(t->cls[ci].code));
        if (departed) {
            S("<span class=\"tag mut\">DEPARTED</span>");
        } else {
            P("<span class=\"tag %s\">%s</span>", kind, txt);
        }
        P("<div class=\"f\">" RUPEE "%d</div>", t->cls[ci].fare);
        if (!departed && ok) {
            P("<a class=\"btn sm\" href=\"/book?train=%s&amp;date=%s&amp;cls=%s\">Book now</a>",
              t->number, date, t->cls[ci].code);
        }
        S("</div>");
    }
    S("</div></div>");
}

/* ================================================================== */
/* Home, search, timetable                                             */
/* ================================================================== */

static void page_home(App *a, Request *req, Response *res) {
    char tomorrow[11];
    char today[11];
    const User *u = me(a, req);
    int i;
    int shown = 0;

    date_today(today);
    date_add_days(today, 1, tomorrow);
    page_head(a, req, res, "Book train tickets");
    S("<section class=\"hero\"><div class=\"wrap\">");
    if (u != NULL) {
        S("<div class=\"hi\">Hi, ");
        E(u->fullname);
        S("!</div>");
    }
    S("<h1>Go somewhere?</h1><p>Search trains, check live berth availability, book for up to six "
      "passengers and get your e-ticket instantly.</p></div></section>");
    S("<main style=\"padding-top:0\"><div class=\"wrap\">");
    flash(req, res);
    S("<div class=\"card searchbox\"><h2>Where to?</h2>");
    search_form(a, res, NULL, NULL, tomorrow, NULL);
    S("</div><div class=\"grid2\">");

    S("<div class=\"card\"><h2>Popular routes</h2><div class=\"row\">");
    for (i = 0; i < a->ntrains && shown < 8; i++) {
        const Train *t = &a->trains[i];
        if (!t->active) {
            continue;
        }
        S("<a class=\"pill\" href=\"/search?from=");
        sb_url(&res->body, t->from);
        S("&amp;to=");
        sb_url(&res->body, t->to);
        P("&amp;date=%s\">", tomorrow);
        E(t->from);
        S(" " ARROW " ");
        E(t->to);
        S("</a>");
        shown++;
    }
    S("</div></div>");

    S("<div class=\"card\"><h2>Check PNR status</h2><form method=\"get\" action=\"/pnr\" class=\"grid\">"
      "<div><label>10-digit PNR</label><input name=\"pnr\" inputmode=\"numeric\" maxlength=\"10\" "
      "placeholder=\"e.g. 4210000001\" required></div><div><button class=\"btn dark block\">Check status</button>"
      "</div></form></div></div>");

    S("<div class=\"card\"><h2>How booking works</h2><div class=\"grid2\">"
      "<div class=\"step\"><b class=\"n\">1</b><div><b>Search</b><div class=\"muted\">Pick stations and a date. "
      "Every class shows live availability.</div></div></div>"
      "<div class=\"step\"><b class=\"n\">2</b><div><b>Book</b><div class=\"muted\">Add passengers. Free berths "
      "are confirmed instantly; after that you join the waiting list.</div></div></div>"
      "<div class=\"step\"><b class=\"n\">3</b><div><b>Travel</b><div class=\"muted\">When someone cancels, the "
      "first person on the waiting list gets that berth automatically.</div></div></div>"
      "</div></div>");
    page_close(res);
}

static void page_search(App *a, Request *req, Response *res) {
    char from[40];
    char to[40];
    char date[16];
    char cls[8];
    char pretty[32];
    char prev[11];
    char next[11];
    char today[11];
    char err[160];
    int i;
    int found = 0;
    int not_today = 0;

    qget(req, "from", from, sizeof(from));
    qget(req, "to", to, sizeof(to));
    qget(req, "date", date, sizeof(date));
    qget(req, "cls", cls, sizeof(cls));
    date_today(today);
    if (!date_parse(date, NULL)) {
        date_add_days(today, 1, date);
    }

    page_open(a, req, res, "Search trains");
    S("<div class=\"card\">");
    search_form(a, res, from, to, date, cls);
    S("</div>");

    err[0] = '\0';
    if (from[0] == '\0' || to[0] == '\0') {
        snprintf(err, sizeof(err), "Choose both a From and a To station.");
    } else if (str_ieq(from, to)) {
        snprintf(err, sizeof(err), "From and To stations must be different.");
    } else if (date_diff_days(today, date) < 0) {
        snprintf(err, sizeof(err), "The journey date is in the past.");
    } else if (date_diff_days(today, date) > BOOKING_WINDOW_DAYS) {
        snprintf(err, sizeof(err), "Booking opens only %d days in advance.", BOOKING_WINDOW_DAYS);
    }
    if (err[0] != '\0') {
        alert_bad(res, err);
        page_close(res);
        return;
    }

    date_pretty(date, pretty, sizeof(pretty));
    date_add_days(date, -1, prev);
    date_add_days(date, 1, next);
    S("<div class=\"spread\" style=\"margin-bottom:16px\"><div><h1 class=\"pg\">");
    E(from);
    S(" " ARROW " ");
    E(to);
    P("</h1><div class=\"muted\">%s</div></div><div class=\"row\">", pretty);
    if (date_diff_days(today, prev) >= 0) {
        S("<a class=\"btn ghost sm\" href=\"/search?from=");
        sb_url(&res->body, from);
        S("&amp;to=");
        sb_url(&res->body, to);
        P("&amp;cls=%s&amp;date=%s\">&larr; Previous day</a>", cls, prev);
    }
    S("<a class=\"btn ghost sm\" href=\"/search?from=");
    sb_url(&res->body, from);
    S("&amp;to=");
    sb_url(&res->body, to);
    P("&amp;cls=%s&amp;date=%s\">Next day &rarr;</a></div></div>", cls, next);

    for (i = 0; i < a->ntrains; i++) {
        const Train *t = &a->trains[i];
        if (!t->active || !str_ieq(t->from, from) || !str_ieq(t->to, to)) {
            continue;
        }
        if (cls[0] != '\0' && train_class_index(t, cls) < 0) {
            continue;
        }
        if (!train_runs_on(t, date)) {
            not_today++;
            continue;
        }
        train_card(a, res, t, date, cls);
        found++;
    }
    if (found == 0) {
        S("<div class=\"card\" style=\"text-align:center;padding:40px\"><div style=\"font-size:44px\">&#128648;</div>"
          "<h2>No trains found</h2><p class=\"muted\">Try another date, class or route. "
          "See the full <a href=\"/trains\">timetable</a>.</p></div>");
    }
    if (not_today > 0) {
        P("<p class=\"muted\">%d more train(s) on this route do not run on this day of the week.</p>", not_today);
    }
    page_close(res);
}

static void page_trains(App *a, Request *req, Response *res) {
    char tomorrow[11];
    char today[11];
    int i;
    int j;

    date_today(today);
    date_add_days(today, 1, tomorrow);
    page_open(a, req, res, "Train timetable");
    S("<h1 class=\"pg\">Train timetable</h1><p class=\"sub\">Every train currently running, with classes and fares.</p>");
    S("<div class=\"card tbl\"><table><tr><th>Train</th><th>Route</th><th>Departs</th><th>Arrives</th>"
      "<th>Duration</th><th>Runs on</th><th>Classes &amp; fares</th><th></th></tr>");
    for (i = 0; i < a->ntrains; i++) {
        const Train *t = &a->trains[i];
        char dur[24];
        if (!t->active) {
            continue;
        }
        fmt_duration(journey_minutes(t), dur, sizeof(dur));
        P("<tr><td><b>%s</b><div class=\"muted\">", t->number);
        E(t->name);
        S("</div></td><td>");
        E(t->from);
        S(" " ARROW " ");
        E(t->to);
        P("<div class=\"muted\">%d km</div></td><td>%s</td><td>%s</td><td>%s</td><td>",
          t->distance, t->dep, t->arr, dur);
        days_block(res, t->days);
        S("</td><td>");
        for (j = 0; j < t->ncls; j++) {
            P("<div><b>%s</b> " RUPEE "%d</div>", t->cls[j].code, t->cls[j].fare);
        }
        S("</td><td><a class=\"btn sm\" href=\"/search?from=");
        sb_url(&res->body, t->from);
        S("&amp;to=");
        sb_url(&res->body, t->to);
        P("&amp;date=%s\">Check</a></td></tr>", tomorrow);
    }
    S("</table></div>");
    page_close(res);
}

/* ================================================================== */
/* Booking flow                                                        */
/* ================================================================== */

/* Read passenger rows p1n/p1a/p1g ... p6n/p6a/p6g from the POST body */
static int read_passengers(Request *req, Passenger *pax, int *npax, int *only_cnf,
                           char *err, size_t errn) {
    int i;
    int ok = 1;
    char v[8];

    *npax = 0;
    err[0] = '\0';
    for (i = 1; i <= MAX_PAX; i++) {
        char key[16];
        char name[64];
        char age[16];
        char gender[8];
        Passenger *p = &pax[*npax];

        snprintf(key, sizeof(key), "p%dn", i);
        fget(req, key, name, sizeof(name));
        snprintf(key, sizeof(key), "p%da", i);
        fget(req, key, age, sizeof(age));
        snprintf(key, sizeof(key), "p%dg", i);
        fget(req, key, gender, sizeof(gender));
        if (name[0] == '\0' && age[0] == '\0') {
            continue;
        }
        memset(p, 0, sizeof(*p));
        str_copy(p->name, sizeof(p->name), name);
        if (!parse_int(age, 1, 120, &p->age)) {
            p->age = 0;
        }
        p->gender = (strlen(gender) == 1 && strchr("MFO", gender[0])) ? gender[0] : 'M';
        if (ok && !valid_person_name(name)) {
            snprintf(err, errn, "Passenger %d: enter a name of 2-40 letters.", i);
            ok = 0;
        } else if (ok && p->age == 0) {
            snprintf(err, errn, "Passenger %d: enter an age between 1 and 120.", i);
            ok = 0;
        } else if (ok && !valid_gender(gender, NULL)) {
            snprintf(err, errn, "Passenger %d: choose a gender.", i);
            ok = 0;
        }
        (*npax)++;
    }
    *only_cnf = fget(req, "oc", v, sizeof(v)) && strcmp(v, "1") == 0;
    if (ok && *npax == 0) {
        snprintf(err, errn, "Add at least one passenger.");
        ok = 0;
    }
    return ok;
}

static void hidden(Response *res, const char *name, const char *value) {
    P("<input type=\"hidden\" name=\"%s\" value=\"", name);
    E(value);
    S("\">");
}

static void journey_summary(App *a, Response *res, const Train *t, int ci, const char *date) {
    char pretty[32];
    char txt[32];
    const char *kind;
    date_pretty(date, pretty, sizeof(pretty));
    availability(a, t, ci, date, txt, sizeof(txt), &kind);
    S("<div class=\"tc-top\"><div><span class=\"tname\">");
    E(t->name);
    P("</span><span class=\"tno\">#%s</span></div><span class=\"tag %s\">%s</span></div>", t->number, kind, txt);
    route_block(res, t, date);
    P("<div class=\"kv\"><div><div class=\"k\">Date</div><div class=\"v\">%s</div></div>"
      "<div><div class=\"k\">Class</div><div class=\"v\">%s</div></div>"
      "<div><div class=\"k\">Fare / passenger</div><div class=\"v\">" RUPEE "%d</div></div></div>",
      pretty, class_label(t->cls[ci].code), t->cls[ci].fare);
}

static void book_form(App *a, Request *req, Response *res, const Train *t, int ci,
                      const char *date, const Passenger *pax, int npax, int only_cnf,
                      const char *err) {
    int i;
    page_open(a, req, res, "Passenger details");
    S("<h1 class=\"pg\">Passenger details</h1><p class=\"sub\">Up to six passengers per ticket.</p>");
    if (err != NULL && err[0] != '\0') {
        alert_bad(res, err);
    }
    S("<div class=\"card\">");
    journey_summary(a, res, t, ci, date);
    S("</div><form method=\"post\" action=\"/book\" class=\"card\"><h2>Passengers</h2>");
    hidden(res, "train", t->number);
    hidden(res, "date", date);
    hidden(res, "cls", t->cls[ci].code);
    hidden(res, "step", "review");
    S("<div class=\"tbl\"><table><tr><th>#</th><th>Full name</th><th style=\"width:110px\">Age</th>"
      "<th style=\"width:150px\">Gender</th></tr>");
    for (i = 0; i < MAX_PAX; i++) {
        const Passenger *p = i < npax ? &pax[i] : NULL;
        char g = p ? p->gender : 'M';
        P("<tr><td><b>%d</b></td><td><input name=\"p%dn\" maxlength=\"40\" placeholder=\"%s\" value=\"",
          i + 1, i + 1, i == 0 ? "Name as on ID card" : "Optional");
        if (p) {
            E(p->name);
        }
        P("\"%s></td><td><input name=\"p%da\" type=\"number\" min=\"1\" max=\"120\" value=\"",
          i == 0 ? " required" : "", i + 1);
        if (p && p->age > 0) {
            P("%d", p->age);
        }
        P("\"></td><td><select name=\"p%dg\">"
          "<option value=\"M\"%s>Male</option><option value=\"F\"%s>Female</option>"
          "<option value=\"O\"%s>Other</option></select></td></tr>",
          i + 1, g == 'M' ? " selected" : "", g == 'F' ? " selected" : "", g == 'O' ? " selected" : "");
    }
    P("</table></div><p><label class=\"check\"><input type=\"checkbox\" name=\"oc\" value=\"1\"%s>"
      "Book only if every passenger gets a confirmed berth</label></p>", only_cnf ? " checked" : "");
    P("<p class=\"muted\">Berths are given lowest number first. When the class is full, passengers join "
      "the waiting list (up to %d per class) and move up automatically when someone cancels.</p>", WL_LIMIT);
    S("<button class=\"btn\">Continue to review</button></form>");
    S("<div class=\"card\"><h2>Seat map</h2>");
    seat_map(a, res, t, ci, date, NULL);
    S("</div>");
    page_close(res);
}

static void book_review(App *a, Request *req, Response *res, const Train *t, int ci,
                        const char *date, const Passenger *pax, int npax, int only_cnf) {
    int i;
    int free_seats = rail_free_seats(a, t, ci, date);
    int wl = rail_wl_count(a, t, ci, date);
    int total = t->cls[ci].fare * npax;

    page_open(a, req, res, "Review booking");
    S("<h1 class=\"pg\">Review &amp; pay</h1><p class=\"sub\">Check the details before you confirm.</p>");
    S("<div class=\"card\">");
    journey_summary(a, res, t, ci, date);
    S("</div><div class=\"card tbl\"><h2>Passengers</h2><table><tr><th>#</th><th>Name</th><th>Age</th>"
      "<th>Gender</th><th>Expected status</th></tr>");
    for (i = 0; i < npax; i++) {
        P("<tr><td>%d</td><td><b>", i + 1);
        E(pax[i].name);
        P("</b></td><td>%d</td><td>%s</td><td>", pax[i].age, gender_name(pax[i].gender));
        if (free_seats > 0) {
            S("<span class=\"tag ok\">CONFIRMED</span>");
            free_seats--;
        } else {
            P("<span class=\"tag wl\">WL %d</span>", ++wl);
        }
        S("</td></tr>");
    }
    P("</table></div><div class=\"card\"><div class=\"spread\"><div><div class=\"muted\">%d passenger(s) "
      "&times; " RUPEE "%d</div><div class=\"total\">Total " RUPEE "%d</div></div><div class=\"row\">",
      npax, t->cls[ci].fare, total);

    /* Edit form (goes back to the passenger form with values filled in) */
    S("<form method=\"post\" action=\"/book\">");
    hidden(res, "train", t->number);
    hidden(res, "date", date);
    hidden(res, "cls", t->cls[ci].code);
    hidden(res, "step", "edit");
    for (i = 0; i < npax; i++) {
        char key[16];
        char age[8];
        char g[2];
        snprintf(key, sizeof(key), "p%dn", i + 1); hidden(res, key, pax[i].name);
        snprintf(key, sizeof(key), "p%da", i + 1); snprintf(age, sizeof(age), "%d", pax[i].age); hidden(res, key, age);
        snprintf(key, sizeof(key), "p%dg", i + 1); g[0] = pax[i].gender; g[1] = '\0'; hidden(res, key, g);
    }
    if (only_cnf) {
        hidden(res, "oc", "1");
    }
    S("<button class=\"btn ghost\">Edit passengers</button></form>");

    /* Confirm form */
    S("<form method=\"post\" action=\"/book\">");
    hidden(res, "train", t->number);
    hidden(res, "date", date);
    hidden(res, "cls", t->cls[ci].code);
    hidden(res, "step", "confirm");
    for (i = 0; i < npax; i++) {
        char key[16];
        char age[8];
        char g[2];
        snprintf(key, sizeof(key), "p%dn", i + 1); hidden(res, key, pax[i].name);
        snprintf(key, sizeof(key), "p%da", i + 1); snprintf(age, sizeof(age), "%d", pax[i].age); hidden(res, key, age);
        snprintf(key, sizeof(key), "p%dg", i + 1); g[0] = pax[i].gender; g[1] = '\0'; hidden(res, key, g);
    }
    if (only_cnf) {
        hidden(res, "oc", "1");
    }
    P("<button class=\"btn\">Pay " RUPEE "%d &amp; book</button></form></div></div>"
      "<p class=\"muted\" style=\"margin-bottom:0\">Payment is simulated in this project; no real money is "
      "charged.</p></div>", total);
    page_close(res);
}

static void page_book(App *a, Request *req, Response *res) {
    char tn[16];
    char date[16];
    char cls[8];
    char step[16];
    char err[200];
    Train *t;
    int ci;
    Passenger pax[MAX_PAX];
    int npax = 0;
    int only_cnf = 0;

    if (!need_login(a, req, res)) {
        return;
    }
    if (is_post(req)) {
        fget(req, "train", tn, sizeof(tn));
        fget(req, "date", date, sizeof(date));
        fget(req, "cls", cls, sizeof(cls));
        fget(req, "step", step, sizeof(step));
    } else {
        qget(req, "train", tn, sizeof(tn));
        qget(req, "date", date, sizeof(date));
        qget(req, "cls", cls, sizeof(cls));
        step[0] = '\0';
    }
    t = rail_find_train(a, tn);
    ci = train_class_index(t, cls);
    if (t == NULL || ci < 0) {
        error_page(a, req, res, 404, "Train not found", "That train or class does not exist.");
        return;
    }
    if (!rail_check_journey(a, t, date, err, sizeof(err))) {
        error_page(a, req, res, 400, "Cannot book this journey", err);
        return;
    }

    if (!is_post(req)) {
        book_form(a, req, res, t, ci, date, NULL, 0, 0, NULL);
        return;
    }

    if (!read_passengers(req, pax, &npax, &only_cnf, err, sizeof(err))) {
        res->status = 400;
        book_form(a, req, res, t, ci, date, pax, npax, only_cnf, err);
        return;
    }
    if (strcmp(step, "edit") == 0) {
        book_form(a, req, res, t, ci, date, pax, npax, only_cnf, NULL);
    } else if (strcmp(step, "confirm") == 0) {
        Booking *b = NULL;
        char loc[64];
        if (rail_book(a, a->users[req->user].username, t, date, cls, pax, npax, only_cnf,
                      &b, err, sizeof(err)) != 0) {
            res->status = 409;
            book_form(a, req, res, t, ci, date, pax, npax, only_cnf, err);
            return;
        }
        store_save(a);
        printf("Booked PNR %s: %s %s %s, %d passenger(s) by %s\n", b->pnr, b->train, b->date,
               b->cls, b->npax, b->user);
        snprintf(loc, sizeof(loc), "/ticket?pnr=%s&msg=booked", b->pnr);
        redirect(res, loc);
    } else {
        int fs = rail_free_seats(a, t, ci, date);
        int wl_free = WL_LIMIT - rail_wl_count(a, t, ci, date);
        if (only_cnf && fs < npax) {
            snprintf(err, sizeof(err), "Only %d confirmed berth(s) left. Untick the \"confirmed only\" "
                     "box to accept waiting-list tickets.", fs > 0 ? fs : 0);
            book_form(a, req, res, t, ci, date, pax, npax, only_cnf, err);
        } else if (fs + wl_free < npax) {
            snprintf(err, sizeof(err), "Only %d berth(s) and waiting-list slot(s) left.",
                     fs + wl_free > 0 ? fs + wl_free : 0);
            book_form(a, req, res, t, ci, date, pax, npax, only_cnf, err);
        } else {
            book_review(a, req, res, t, ci, date, pax, npax, only_cnf);
        }
    }
}

/* ================================================================== */
/* Ticket, PNR status, trips                                           */
/* ================================================================== */

static int can_view(App *a, const Request *req, const Booking *b) {
    return req->user >= 0 && (is_admin(a, req) || strcmp(a->users[req->user].username, b->user) == 0);
}

static void barcode(Response *res, const char *pnr) {
    const char *p;
    S("<div class=\"barcode\">");
    for (p = pnr; *p != '\0'; p++) {
        int d = *p - '0';
        P("<i style=\"width:%dpx\"></i><i style=\"width:1px;background:none\"></i>"
          "<i style=\"width:%dpx\"></i><i style=\"width:%dpx;background:none\"></i>"
          "<i style=\"width:%dpx\"></i>", 1 + d % 3, 2 + (d * 7) % 3, 1 + d % 2, 1 + (d + 1) % 4);
    }
    S("</div>");
    P("<div class=\"pnr\">%s</div>", pnr);
}

static void page_ticket(App *a, Request *req, Response *res) {
    char pnr[16];
    char pretty[32];
    char arr_date[11];
    char arr_pretty[32];
    char when[40];
    char sum[40];
    const char *kind;
    Booking *b;
    Train *t;
    int i;
    int refund;
    int ci;
    double h;

    if (!need_login(a, req, res)) {
        return;
    }
    qget(req, "pnr", pnr, sizeof(pnr));
    b = rail_find_booking(a, pnr);
    if (b == NULL || !can_view(a, req, b)) {
        error_page(a, req, res, 404, "Ticket not found", "No ticket with that PNR belongs to your account.");
        return;
    }
    t = rail_find_train(a, b->train);
    if (t == NULL) {
        error_page(a, req, res, 404, "Train missing", "The train on this ticket no longer exists.");
        return;
    }
    ci = train_class_index(t, b->cls);
    date_pretty(b->date, pretty, sizeof(pretty));
    arrival_date(t, b->date, arr_date);
    date_pretty(arr_date, arr_pretty, sizeof(arr_pretty));
    format_timestamp(b->booked_at, when, sizeof(when));
    booking_summary(b, sum, sizeof(sum), &kind);
    refund = booking_refund_total(b);
    h = booking_hours_left(a, b);

    page_open(a, req, res, "E-ticket");
    S("<div class=\"pass\"><div class=\"pass-top\"><div class=\"pass-row\"><div>"
      "<div class=\"muted\">Departure</div><div class=\"big\">");
    E(t->from);
    P("</div><div>%s" DOT "%s</div></div><div style=\"text-align:right\"><div class=\"muted\">Arrival</div>"
      "<div class=\"big\">", t->dep, pretty);
    E(t->to);
    P("</div><div>%s" DOT "%s</div></div></div></div>", t->arr, arr_pretty);

    S("<div class=\"pass-mid\"><div class=\"spread\" style=\"margin-bottom:14px\"><div><span class=\"tname\">");
    E(t->name);
    P("</span><span class=\"tno\">#%s</span></div><span class=\"tag %s\">%s</span></div>", t->number, kind, sum);
    P("<div class=\"kv\"><div><div class=\"k\">PNR</div><div class=\"v\">%s</div></div>"
      "<div><div class=\"k\">Class</div><div class=\"v\">%s</div></div>"
      "<div><div class=\"k\">Distance</div><div class=\"v\">%d km</div></div>"
      "<div><div class=\"k\">Booked on</div><div class=\"v\">%s</div></div></div>",
      b->pnr, class_label(b->cls), t->distance, when);
    S("<div class=\"tbl\" style=\"margin-top:16px\"><table><tr><th>#</th><th>Passenger</th><th>Age</th>"
      "<th>Booking status</th><th>Current status</th>");
    if (refund > 0) {
        S("<th>Refund</th>");
    }
    S("</tr>");
    for (i = 0; i < b->npax; i++) {
        const Passenger *p = &b->pax[i];
        char s1[48];
        char s2[48];
        const char *k1;
        const char *k2;
        k1 = status_str(b->cls, p->bk_status, p->bk_no, s1, sizeof(s1));
        k2 = status_str(b->cls, p->status, p->seat, s2, sizeof(s2));
        P("<tr><td>%d</td><td><b>", i + 1);
        E(p->name);
        P("</b></td><td>%d %c</td><td><span class=\"tag %s\">%s</span></td>"
          "<td><span class=\"tag %s\">%s</span></td>",
          p->age, p->gender, k1, s1, k2, s2);
        if (refund > 0) {
            if (p->status == PAX_CAN) {
                P("<td>" RUPEE "%d</td>", p->refund);
            } else {
                S("<td>-</td>");
            }
        }
        S("</tr>");
    }
    S("</table></div></div>");

    S("<div class=\"pass-bot\"><div class=\"spread\"><div>");
    P("<div class=\"muted\">Total fare</div><div class=\"total\">" RUPEE "%d</div>", b->fare_each * b->npax);
    if (refund > 0) {
        P("<div class=\"muted\">Refunded " RUPEE "%d" DOT "Net paid " RUPEE "%d</div>",
          refund, b->fare_each * b->npax - refund);
    }
    S("</div><div class=\"noprint row\">");
    if (booking_active_pax(b) > 0 && h > 0) {
        P("<a class=\"btn ghost\" href=\"/cancel?pnr=%s\">Cancel ticket</a>", b->pnr);
    }
    S("<a class=\"btn dark\" href=\"/mybookings\">My trips</a></div></div>");
    barcode(res, b->pnr);
    P("<p class=\"muted\" style=\"text-align:center;margin:4px 0 0\">%s" DOT
      "Carry a valid photo ID" DOT "Press Ctrl+P to print</p></div></div>",
      h > 4 ? "Chart not prepared yet" : h > 0 ? "Chart prepared" : "Journey completed");

    if (ci >= 0 && h > 0) {
        S("<div class=\"card noprint\" style=\"max-width:760px;margin:0 auto\"><h2>Your berths in ");
        S(class_label(b->cls));
        S("</h2>");
        seat_map(a, res, t, ci, b->date, b);
        S("</div>");
    }
    page_close(res);
}

static void page_pnr(App *a, Request *req, Response *res) {
    char pnr[16];
    Booking *b;
    int i;

    qget(req, "pnr", pnr, sizeof(pnr));
    page_open(a, req, res, "PNR status");
    S("<h1 class=\"pg\">PNR status</h1><p class=\"sub\">Check the live status of any ticket.</p>"
      "<div class=\"card\"><form method=\"get\" action=\"/pnr\" class=\"grid\"><div><label>PNR number</label>"
      "<input name=\"pnr\" inputmode=\"numeric\" maxlength=\"10\" required value=\"");
    E(pnr);
    S("\"></div><div><button class=\"btn block\">Get status</button></div></form></div>");

    if (pnr[0] == '\0') {
        page_close(res);
        return;
    }
    b = rail_find_booking(a, pnr);
    if (b == NULL) {
        alert_bad(res, "No ticket found with that PNR. Check the number and try again.");
        page_close(res);
        return;
    }
    {
        Train *t = rail_find_train(a, b->train);
        char pretty[32];
        double h = booking_hours_left(a, b);
        date_pretty(b->date, pretty, sizeof(pretty));
        P("<div class=\"card\"><div class=\"spread\"><h2 style=\"margin:0\">PNR %s</h2><span class=\"tag mut\">%s"
          "</span></div>", b->pnr, h > 4 ? "Chart not prepared" : h > 0 ? "Chart prepared" : "Train departed");
        if (t != NULL) {
            S("<p><b>");
            E(t->name);
            P("</b> #%s<br>", t->number);
            E(t->from);
            S(" " ARROW " ");
            E(t->to);
            P(DOT "%s" DOT "%s</p>", pretty, class_label(b->cls));
        }
        S("<div class=\"tbl\"><table><tr><th>Passenger</th><th>Booking status</th><th>Current status</th></tr>");
        for (i = 0; i < b->npax; i++) {
            char s1[48];
            char s2[48];
            const char *k1 = status_str(b->cls, b->pax[i].bk_status, b->pax[i].bk_no, s1, sizeof(s1));
            const char *k2 = status_str(b->cls, b->pax[i].status, b->pax[i].seat, s2, sizeof(s2));
            P("<tr><td>Passenger %d</td><td><span class=\"tag %s\">%s</span></td>"
              "<td><span class=\"tag %s\">%s</span></td></tr>", i + 1, k1, s1, k2, s2);
        }
        S("</table></div><p class=\"muted\" style=\"margin-bottom:0\">Passenger names are hidden on this public "
          "page. Log in to see the full e-ticket.</p></div>");
    }
    page_close(res);
}

static void page_mybookings(App *a, Request *req, Response *res) {
    const char *user;
    Booking *b;
    Booking **list;
    int n = 0;
    int i;
    char today[11];

    if (!need_login(a, req, res)) {
        return;
    }
    user = a->users[req->user].username;
    date_today(today);
    page_open(a, req, res, "My trips");
    S("<div class=\"spread\"><div><h1 class=\"pg\">My trips</h1><p class=\"sub\">Every ticket booked from "
      "your account.</p></div><a class=\"btn\" href=\"/\">Book a new ticket</a></div>");

    list = (Booking **)malloc(sizeof(Booking *) * (size_t)(a->nbookings + 1));
    if (list != NULL) {
        for (b = a->bk_head; b != NULL; b = b->next) {
            if (strcmp(b->user, user) == 0) {
                list[n++] = b;
            }
        }
    }
    if (n == 0) {
        S("<div class=\"card\" style=\"text-align:center;padding:40px\"><div style=\"font-size:44px\">&#127915;</div>"
          "<h2>No trips yet</h2><p class=\"muted\">Your tickets will show up here after you book.</p></div>");
    } else {
        S("<div class=\"card tbl\"><table><tr><th>PNR</th><th>Train</th><th>Journey</th><th>Class</th>"
          "<th>Passengers</th><th>Status</th><th>Amount</th><th></th></tr>");
        for (i = n - 1; i >= 0; i--) {
            Train *t;
            char pretty[32];
            char sum[40];
            const char *kind;
            int past;
            b = list[i];
            t = rail_find_train(a, b->train);
            past = booking_hours_left(a, b) <= 0;
            date_pretty(b->date, pretty, sizeof(pretty));
            booking_summary(b, sum, sizeof(sum), &kind);
            P("<tr><td><a href=\"/ticket?pnr=%s\"><b>%s</b></a></td><td><b>%s</b> ", b->pnr, b->pnr, b->train);
            if (t != NULL) {
                E(t->name);
                S("<div class=\"muted\">");
                E(t->from);
                S(" " ARROW " ");
                E(t->to);
                S("</div>");
            }
            P("</td><td>%s%s</td><td>%s</td><td>%d</td><td><span class=\"tag %s\">%s</span></td>"
              "<td>" RUPEE "%d</td><td><a class=\"btn sm ghost\" href=\"/ticket?pnr=%s\">View</a></td></tr>",
              pretty, past ? "<div class=\"muted\">Completed</div>" : "", b->cls, b->npax, kind, sum,
              b->fare_each * b->npax - booking_refund_total(b), b->pnr);
        }
        S("</table></div>");
    }
    free(list);
    page_close(res);
}

/* ================================================================== */
/* Cancellation                                                        */
/* ================================================================== */

static void cancel_form(App *a, Request *req, Response *res, Booking *b, const char *err) {
    int i;
    double h = booking_hours_left(a, b);

    page_open(a, req, res, "Cancel ticket");
    P("<h1 class=\"pg\">Cancel ticket %s</h1><p class=\"sub\">Choose the passengers to cancel. "
      "The refund is worked out from the time left before departure.</p>", b->pnr);
    if (err != NULL) {
        alert_bad(res, err);
    }
    P("<form method=\"post\" action=\"/cancel\" class=\"card tbl\"><input type=\"hidden\" name=\"pnr\" value=\"%s\">"
      "<table><tr><th></th><th>Passenger</th><th>Current status</th><th>Fare</th><th>Refund if cancelled now</th></tr>",
      b->pnr);
    for (i = 0; i < b->npax; i++) {
        const Passenger *p = &b->pax[i];
        char s[48];
        const char *k = status_str(b->cls, p->status, p->seat, s, sizeof(s));
        if (p->status == PAX_CAN) {
            continue;
        }
        P("<tr><td><input type=\"checkbox\" name=\"c%d\" value=\"1\" checked></td><td><b>", i + 1);
        E(p->name);
        P("</b></td><td><span class=\"tag %s\">%s</span></td><td>" RUPEE "%d</td><td><b>" RUPEE "%d</b></td></tr>",
          k, s, b->fare_each, rail_refund_for(a, b, i));
    }
    P("</table><p class=\"muted\">Refund rules: waiting list " RUPEE "60 fee" DOT "confirmed more than 48 h "
      "before departure: flat class fee" DOT "12-48 h: 25%% deducted" DOT "4-12 h: 50%% deducted" DOT
      "under 4 h: no refund. Time left now: <b>%.0f h</b>.</p>", h);
    P("<div class=\"row\"><button class=\"btn red\">Cancel selected</button>"
      "<a class=\"btn ghost\" href=\"/ticket?pnr=%s\">Keep my ticket</a></div></form>", b->pnr);
    page_close(res);
}

static void page_cancel(App *a, Request *req, Response *res) {
    char pnr[16];
    char err[200];
    Booking *b;

    if (!need_login(a, req, res)) {
        return;
    }
    if (is_post(req)) {
        fget(req, "pnr", pnr, sizeof(pnr));
    } else {
        qget(req, "pnr", pnr, sizeof(pnr));
    }
    b = rail_find_booking(a, pnr);
    if (b == NULL || !can_view(a, req, b)) {
        error_page(a, req, res, 404, "Ticket not found", "No ticket with that PNR belongs to your account.");
        return;
    }
    if (booking_active_pax(b) == 0) {
        error_page(a, req, res, 409, "Already cancelled", "Every passenger on this ticket is already cancelled.");
        return;
    }
    if (booking_hours_left(a, b) <= 0) {
        error_page(a, req, res, 409, "Too late to cancel", "This train has already departed.");
        return;
    }
    if (is_post(req)) {
        int sel[MAX_PAX];
        int i;
        char loc[64];
        for (i = 0; i < MAX_PAX; i++) {
            char key[16];
            char v[8];
            snprintf(key, sizeof(key), "c%d", i + 1);
            sel[i] = fget(req, key, v, sizeof(v)) && strcmp(v, "1") == 0;
        }
        if (rail_cancel(a, b, sel, err, sizeof(err)) < 0) {
            res->status = 400;
            cancel_form(a, req, res, b, err);
            return;
        }
        store_save(a);
        printf("Cancelled passengers on PNR %s (refund so far Rs %d)\n", b->pnr, booking_refund_total(b));
        snprintf(loc, sizeof(loc), "/ticket?pnr=%s&msg=cancelled", b->pnr);
        redirect(res, loc);
        return;
    }
    cancel_form(a, req, res, b, NULL);
}

/* ================================================================== */
/* Accounts                                                            */
/* ================================================================== */

static void set_session_cookie(Response *res, const char *token) {
    snprintf(res->cookie, sizeof(res->cookie),
             "sid=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=%d", token, SESSION_HOURS * 3600);
}

static void auth_page(App *a, Request *req, Response *res, int is_register,
                      const char *err, const char *username, const char *fullname, const char *next) {
    page_open(a, req, res, is_register ? "Create account" : "Log in");
    S("<div class=\"narrow\"><div class=\"card\" style=\"padding:32px\">");
    P("<h1 class=\"pg\">%s</h1><p class=\"sub\">%s</p>",
      is_register ? "Create your account" : "Welcome back",
      is_register ? "It takes less than a minute." : "Log in to book and manage your tickets.");
    if (err != NULL) {
        alert_bad(res, err);
    }
    P("<form method=\"post\" action=\"/%s\">", is_register ? "register" : "login");
    hidden(res, "next", next);
    if (is_register) {
        S("<p><label>Full name</label><input name=\"fullname\" maxlength=\"40\" required value=\"");
        E(fullname);
        S("\"></p>");
    }
    S("<p><label>Username</label><input name=\"username\" maxlength=\"20\" autocomplete=\"username\" required value=\"");
    E(username);
    P("\"></p><p><label>Password</label><input type=\"password\" name=\"password\" maxlength=\"64\" "
      "autocomplete=\"%s\" required></p>", is_register ? "new-password" : "current-password");
    if (is_register) {
        S("<p><label>Confirm password</label><input type=\"password\" name=\"password2\" maxlength=\"64\" "
          "autocomplete=\"new-password\" required></p><p class=\"muted\">Username: 3-20 lowercase letters, digits "
          "or _. Password: at least 6 characters with a letter and a digit.</p>");
    }
    P("<button class=\"btn block\">%s</button></form>", is_register ? "Create account" : "Log in");
    if (is_register) {
        S("<p class=\"muted\" style=\"text-align:center\">Already registered? <a href=\"/login?next=");
    } else {
        S("<p class=\"muted\" style=\"text-align:center\">New here? <a href=\"/register?next=");
    }
    sb_url(&res->body, next);
    P("\">%s</a></p></div></div>", is_register ? "Log in" : "Create an account");
    page_close(res);
}

static void page_login(App *a, Request *req, Response *res, int is_register) {
    char next[512];
    char username[40];
    char fullname[64];
    char password[80];
    char password2[80];
    char err[200];
    int u;

    if (is_post(req)) {
        fget(req, "next", next, sizeof(next));
    } else {
        qget(req, "next", next, sizeof(next));
    }
    str_copy(next, sizeof(next), safe_next(next));

    if (!is_post(req)) {
        if (req->user >= 0) {
            redirect(res, next);
            return;
        }
        auth_page(a, req, res, is_register, NULL, "", "", next);
        return;
    }

    fget(req, "username", username, sizeof(username));
    str_lower(username);
    form_get(req->body, "password", password, sizeof(password));

    if (is_register) {
        fget(req, "fullname", fullname, sizeof(fullname));
        form_get(req->body, "password2", password2, sizeof(password2));
        if (strcmp(password, password2) != 0) {
            res->status = 400;
            auth_page(a, req, res, 1, "The two passwords do not match.", username, fullname, next);
            return;
        }
        u = auth_register(a, username, fullname, password, 0, err, sizeof(err));
        if (u < 0) {
            res->status = 400;
            auth_page(a, req, res, 1, err, username, fullname, next);
            return;
        }
        store_save(a);
        printf("New user registered: %s\n", username);
    } else {
        u = auth_login(a, username, password);
        if (u < 0) {
            res->status = 400;
            auth_page(a, req, res, 0, "Wrong username or password.", username, "", next);
            return;
        }
    }
    set_session_cookie(res, auth_new_session(a, u));
    if (strcmp(next, "/") == 0) {
        redirect(res, is_register ? "/?msg=welcome" : "/?msg=hello");
    } else {
        redirect(res, next);
    }
}

static void page_logout(App *a, Request *req, Response *res) {
    if (req->sid[0] != '\0') {
        auth_end_session(a, req->sid);
    }
    str_copy(res->cookie, sizeof(res->cookie), "sid=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    redirect(res, "/?msg=bye");
}

static void page_account(App *a, Request *req, Response *res) {
    const User *u;
    char cur[80];
    char p1[80];
    char p2[80];
    char err[200];
    char joined[40];
    Booking *b;
    int trips = 0;

    if (!need_login(a, req, res)) {
        return;
    }
    u = &a->users[req->user];
    err[0] = '\0';
    if (is_post(req)) {
        form_get(req->body, "current", cur, sizeof(cur));
        form_get(req->body, "new1", p1, sizeof(p1));
        form_get(req->body, "new2", p2, sizeof(p2));
        if (!auth_verify(a, req->user, cur)) {
            snprintf(err, sizeof(err), "Your current password is not correct.");
        } else if (strcmp(p1, p2) != 0) {
            snprintf(err, sizeof(err), "The new passwords do not match.");
        } else if (auth_password_ok(p1, err, sizeof(err))) {
            auth_set_password(a, req->user, p1);
            store_save(a);
            redirect(res, "/account?msg=pw");
            return;
        }
        res->status = 400;
    }
    for (b = a->bk_head; b != NULL; b = b->next) {
        if (strcmp(b->user, u->username) == 0) {
            trips++;
        }
    }
    format_timestamp(u->created, joined, sizeof(joined));
    page_open(a, req, res, "My account");
    S("<h1 class=\"pg\">My account</h1><p class=\"sub\">Profile and security.</p><div class=\"grid2\">");
    S("<div class=\"card\"><h2>Profile</h2><div class=\"kv\"><div><div class=\"k\">Name</div><div class=\"v\">");
    E(u->fullname);
    S("</div></div><div><div class=\"k\">Username</div><div class=\"v\">");
    E(u->username);
    P("</div></div><div><div class=\"k\">Role</div><div class=\"v\">%s</div></div>"
      "<div><div class=\"k\">Tickets</div><div class=\"v\">%d</div></div>"
      "<div><div class=\"k\">Member since</div><div class=\"v\">%s</div></div></div></div>",
      u->is_admin ? "Admin" : "Passenger", trips, joined);
    S("<form method=\"post\" action=\"/account\" class=\"card\"><h2>Change password</h2>");
    if (err[0] != '\0') {
        alert_bad(res, err);
    }
    S("<p><label>Current password</label><input type=\"password\" name=\"current\" required></p>"
      "<p><label>New password</label><input type=\"password\" name=\"new1\" required></p>"
      "<p><label>Repeat new password</label><input type=\"password\" name=\"new2\" required></p>"
      "<button class=\"btn\">Update password</button></form></div>");
    page_close(res);
}

/* ================================================================== */
/* Admin                                                               */
/* ================================================================== */

static const char *next_run_date(const Train *t, char *out) {
    char today[11];
    int i;
    date_today(today);
    for (i = 0; i < 8; i++) {
        date_add_days(today, i, out);
        if (train_runs_on(t, out) && (i > 0 || hours_until(out, t->dep) > 0)) {
            return out;
        }
    }
    date_add_days(today, 1, out);
    return out;
}

static void page_admin(App *a, Request *req, Response *res) {
    Booking *b;
    int cnf = 0;
    int wl = 0;
    int can = 0;
    long revenue = 0;
    long refunds = 0;
    int active_trains = 0;
    int i;
    int shown;

    if (!need_admin(a, req, res)) {
        return;
    }
    for (b = a->bk_head; b != NULL; b = b->next) {
        for (i = 0; i < b->npax; i++) {
            if (b->pax[i].status == PAX_CNF) cnf++;
            else if (b->pax[i].status == PAX_WL) wl++;
            else can++;
        }
        revenue += (long)b->fare_each * b->npax;
        refunds += booking_refund_total(b);
    }
    for (i = 0; i < a->ntrains; i++) {
        active_trains += a->trains[i].active;
    }

    page_open(a, req, res, "Admin dashboard");
    S("<div class=\"spread\"><div><h1 class=\"pg\">Station master dashboard</h1><p class=\"sub\">Trains, "
      "bookings and passengers at a glance.</p></div><div class=\"row\"><a class=\"btn\" href=\"/admin/train\">"
      "+ Add train</a><a class=\"btn dark\" href=\"/admin/chart\">Reservation chart</a></div></div>");
    P("<div class=\"stats\"><div class=\"stat hot\"><span class=\"muted\">Net revenue</span><b>" RUPEE "%ld</b>"
      "<span class=\"muted\">after " RUPEE "%ld refunds</span></div>"
      "<div class=\"stat\"><span class=\"muted\">Tickets (PNRs)</span><b>%d</b></div>"
      "<div class=\"stat\"><span class=\"muted\">Confirmed / Waitlisted</span><b>%d / %d</b>"
      "<span class=\"muted\">%d cancelled</span></div>"
      "<div class=\"stat\"><span class=\"muted\">Trains running</span><b>%d / %d</b></div>"
      "<div class=\"stat\"><span class=\"muted\">Registered users</span><b>%d</b></div></div>",
      revenue - refunds, refunds, a->nbookings, cnf, wl, can, active_trains, a->ntrains, a->nusers);

    S("<div class=\"card tbl\"><h2>Trains</h2><table><tr><th>Train</th><th>Route</th><th>Timing</th>"
      "<th>Runs on</th><th>Classes</th><th>Status</th><th></th></tr>");
    for (i = 0; i < a->ntrains; i++) {
        const Train *t = &a->trains[i];
        char nd[11];
        int j;
        P("<tr><td><b>%s</b><div class=\"muted\">", t->number);
        E(t->name);
        S("</div></td><td>");
        E(t->from);
        S(" " ARROW " ");
        E(t->to);
        P("</td><td>%s - %s</td><td>", t->dep, t->arr);
        days_block(res, t->days);
        S("</td><td>");
        for (j = 0; j < t->ncls; j++) {
            P("<div>%s &times; %d" DOT RUPEE "%d</div>", t->cls[j].code, t->cls[j].seats, t->cls[j].fare);
        }
        P("</td><td><span class=\"tag %s\">%s</span></td><td><div class=\"row\">",
          t->active ? "ok" : "mut", t->active ? "Running" : "Disabled");
        P("<a class=\"btn sm ghost\" href=\"/admin/chart?train=%s&amp;date=%s\">Chart</a>",
          t->number, next_run_date(t, nd));
        P("<form method=\"post\" action=\"/admin/toggle\"><input type=\"hidden\" name=\"train\" value=\"%s\">"
          "<button class=\"btn sm %s\">%s</button></form></div></td></tr>",
          t->number, t->active ? "ghost" : "", t->active ? "Disable" : "Enable");
    }
    S("</table></div>");

    S("<div class=\"card tbl\"><h2>Latest bookings</h2>");
    if (a->nbookings == 0) {
        S("<p class=\"muted\">No bookings yet.</p>");
    } else {
        Booking **list = (Booking **)malloc(sizeof(Booking *) * (size_t)a->nbookings);
        int n = 0;
        if (list != NULL) {
            for (b = a->bk_head; b != NULL; b = b->next) {
                list[n++] = b;
            }
            S("<table><tr><th>PNR</th><th>User</th><th>Train</th><th>Date</th><th>Class</th><th>Status</th>"
              "<th>Amount</th></tr>");
            for (i = n - 1, shown = 0; i >= 0 && shown < 15; i--, shown++) {
                char sum[40];
                const char *kind;
                b = list[i];
                booking_summary(b, sum, sizeof(sum), &kind);
                P("<tr><td><a href=\"/ticket?pnr=%s\"><b>%s</b></a></td><td>", b->pnr, b->pnr);
                E(b->user);
                P("</td><td>%s</td><td>%s</td><td>%s</td><td><span class=\"tag %s\">%s</span></td>"
                  "<td>" RUPEE "%d</td></tr>", b->train, b->date, b->cls, kind, sum,
                  b->fare_each * b->npax - booking_refund_total(b));
            }
            S("</table>");
            free(list);
        }
    }
    S("</div>");

    S("<div class=\"card tbl\"><h2>Users</h2><table><tr><th>Username</th><th>Name</th><th>Role</th>"
      "<th>Joined</th></tr>");
    for (i = 0; i < a->nusers; i++) {
        char joined[40];
        format_timestamp(a->users[i].created, joined, sizeof(joined));
        S("<tr><td><b>");
        E(a->users[i].username);
        S("</b></td><td>");
        E(a->users[i].fullname);
        P("</td><td>%s</td><td>%s</td></tr>", a->users[i].is_admin ? "Admin" : "Passenger", joined);
    }
    S("</table></div>");
    page_close(res);
}

static void page_admin_toggle(App *a, Request *req, Response *res) {
    char tn[16];
    Train *t;
    if (!need_admin(a, req, res)) {
        return;
    }
    fget(req, "train", tn, sizeof(tn));
    t = rail_find_train(a, tn);
    if (t != NULL) {
        t->active = !t->active;
        store_save(a);
    }
    redirect(res, "/admin?msg=toggled");
}

static void train_form(App *a, Request *req, Response *res, const Train *t, const char *err) {
    static const char *L[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    static const char *codes[] = {"1A", "2A", "3A", "SL", "CC", "2S"};
    int i;
    int j;

    page_open(a, req, res, "Add train");
    S("<h1 class=\"pg\">Add a train</h1><p class=\"sub\">New trains can be booked straight away.</p>");
    if (err != NULL) {
        alert_bad(res, err);
    }
    S("<form method=\"post\" action=\"/admin/train\" class=\"card\"><div class=\"grid\">");
    S("<div><label>Train number</label><input name=\"number\" maxlength=\"5\" placeholder=\"12345\" required value=\"");
    E(t->number);
    S("\"></div><div><label>Train name</label><input name=\"name\" maxlength=\"40\" required value=\"");
    E(t->name);
    S("\"></div><div><label>From station</label><input name=\"from\" maxlength=\"30\" required value=\"");
    E(t->from);
    S("\"></div><div><label>To station</label><input name=\"to\" maxlength=\"30\" required value=\"");
    E(t->to);
    S("\"></div><div><label>Departure</label><input type=\"time\" name=\"dep\" required value=\"");
    E(t->dep);
    S("\"></div><div><label>Arrival</label><input type=\"time\" name=\"arr\" required value=\"");
    E(t->arr);
    S("\"></div><div><label>Distance (km)</label><input type=\"number\" name=\"km\" min=\"1\" max=\"5000\" required value=\"");
    if (t->distance > 0) {
        P("%d", t->distance);
    }
    S("\"></div></div><h2 style=\"margin-top:22px\">Running days</h2><div class=\"row\">");
    for (i = 0; i < 7; i++) {
        P("<label class=\"check\"><input type=\"checkbox\" name=\"d%d\" value=\"1\"%s>%s</label>",
          i, t->days[i] == '1' ? " checked" : "", L[i]);
    }
    S("</div><h2 style=\"margin-top:22px\">Classes</h2>");
    for (j = 0; j < MAX_CLASSES; j++) {
        const ClassInfo *c = j < t->ncls ? &t->cls[j] : NULL;
        P("<div class=\"grid\" style=\"margin-bottom:10px\"><div><label>Class %d</label><select name=\"c%dcode\">"
          "<option value=\"\">%s</option>", j + 1, j + 1, j == 0 ? "Choose" : "None");
        for (i = 0; i < 6; i++) {
            P("<option value=\"%s\"%s>%s</option>", codes[i],
              (c != NULL && strcmp(c->code, codes[i]) == 0) ? " selected" : "", class_label(codes[i]));
        }
        P("</select></div><div><label>Berths / seats</label><input type=\"number\" name=\"c%dseats\" min=\"1\" "
          "max=\"500\" value=\"", j + 1);
        if (c != NULL) {
            P("%d", c->seats);
        }
        P("\"></div><div><label>Fare (" RUPEE ")</label><input type=\"number\" name=\"c%dfare\" min=\"1\" "
          "max=\"50000\" value=\"", j + 1);
        if (c != NULL) {
            P("%d", c->fare);
        }
        S("\"></div></div>");
    }
    S("<div class=\"row\" style=\"margin-top:16px\"><button class=\"btn\">Add train</button>"
      "<a class=\"btn ghost\" href=\"/admin\">Cancel</a></div></form>");
    page_close(res);
}

static void page_admin_train(App *a, Request *req, Response *res) {
    Train t;
    char err[200];
    char v[64];
    int i;

    if (!need_admin(a, req, res)) {
        return;
    }
    memset(&t, 0, sizeof(t));
    str_copy(t.days, sizeof(t.days), "1111111");
    if (!is_post(req)) {
        train_form(a, req, res, &t, NULL);
        return;
    }
    fget(req, "number", t.number, sizeof(t.number));
    fget(req, "name", t.name, sizeof(t.name));
    fget(req, "from", t.from, sizeof(t.from));
    fget(req, "to", t.to, sizeof(t.to));
    fget(req, "dep", t.dep, sizeof(t.dep));
    fget(req, "arr", t.arr, sizeof(t.arr));
    fget(req, "km", v, sizeof(v));
    if (!parse_int(v, 1, 5000, &t.distance)) {
        t.distance = 0;
    }
    for (i = 0; i < 7; i++) {
        char key[16];
        snprintf(key, sizeof(key), "d%d", i);
        t.days[i] = (fget(req, key, v, sizeof(v)) && strcmp(v, "1") == 0) ? '1' : '0';
    }
    t.days[7] = '\0';
    for (i = 1; i <= MAX_CLASSES; i++) {
        char key[16];
        char code[8];
        ClassInfo *c = &t.cls[t.ncls];
        snprintf(key, sizeof(key), "c%dcode", i);
        fget(req, key, code, sizeof(code));
        if (code[0] == '\0') {
            continue;
        }
        str_copy(c->code, sizeof(c->code), code);
        snprintf(key, sizeof(key), "c%dseats", i);
        fget(req, key, v, sizeof(v));
        if (!parse_int(v, 1, 500, &c->seats)) c->seats = 0;
        snprintf(key, sizeof(key), "c%dfare", i);
        fget(req, key, v, sizeof(v));
        if (!parse_int(v, 1, 50000, &c->fare)) c->fare = 0;
        t.ncls++;
    }
    t.active = 1;
    if (rail_add_train(a, &t, err, sizeof(err)) != 0) {
        res->status = 400;
        train_form(a, req, res, &t, err);
        return;
    }
    store_save(a);
    printf("Admin added train %s %s\n", t.number, t.name);
    redirect(res, "/admin?msg=train");
}

/* Shows the two data structures behind one train/date directly */
static void page_admin_chart(App *a, Request *req, Response *res) {
    char tn[16];
    char date[16];
    char today[11];
    Train *t;
    int ci;
    int i;

    if (!need_admin(a, req, res)) {
        return;
    }
    qget(req, "train", tn, sizeof(tn));
    qget(req, "date", date, sizeof(date));
    date_today(today);
    if (!date_parse(date, NULL)) {
        str_copy(date, sizeof(date), today);
    }
    t = rail_find_train(a, tn);

    page_open(a, req, res, "Reservation chart");
    S("<h1 class=\"pg\">Reservation chart</h1><p class=\"sub\">The confirmed list and the waiting queue, exactly as "
      "they are stored in memory.</p><div class=\"card\"><form method=\"get\" action=\"/admin/chart\" class=\"grid\">"
      "<div><label>Train</label><select name=\"train\">");
    for (i = 0; i < a->ntrains; i++) {
        P("<option value=\"%s\"%s>%s ", a->trains[i].number,
          (t != NULL && t == &a->trains[i]) ? " selected" : "", a->trains[i].number);
        E(a->trains[i].name);
        S("</option>");
    }
    S("</select></div><div><label>Date</label><input type=\"date\" name=\"date\" value=\"");
    E(date);
    S("\"></div><div><button class=\"btn block\">Show chart</button></div></form></div>");

    if (t == NULL) {
        page_close(res);
        return;
    }
    if (!train_runs_on(t, date)) {
        alert_bad(res, "This train does not run on the selected date.");
    }
    for (ci = 0; ci < t->ncls; ci++) {
        Inventory *iv = rail_inventory(a, t->number, date, t->cls[ci].code, 0);
        SeatNode *n;
        int k;

        P("<div class=\"card\"><div class=\"spread\"><h2 style=\"margin:0\">%s</h2><span class=\"muted\">"
          "%d / %d berths booked" DOT "%d / %d on waiting list</span></div>",
          class_label(t->cls[ci].code), iv ? iv->ccount : 0, t->cls[ci].seats, iv ? iv->wcount : 0, WL_LIMIT);
        S("<div class=\"grid2\" style=\"margin-top:14px\"><div class=\"tbl\"><h3>Confirmed &mdash; linked list "
          "(head &rarr; tail, sorted by berth)</h3>");
        if (iv == NULL || iv->confirmed == NULL) {
            S("<p class=\"muted\">head &rarr; NULL (no confirmed passengers)</p>");
        } else {
            S("<table><tr><th>Node</th><th>Berth</th><th>PNR</th><th>Passenger</th></tr>");
            for (n = iv->confirmed, k = 1; n != NULL; n = n->next, k++) {
                char lbl[40];
                seat_label(t->cls[ci].code, n->bk->pax[n->pi].seat, lbl, sizeof(lbl));
                P("<tr><td>%d</td><td><span class=\"tag ok\">%s</span></td><td><a href=\"/ticket?pnr=%s\">%s</a></td><td>",
                  k, lbl, n->bk->pnr, n->bk->pnr);
                E(n->bk->pax[n->pi].name);
                P(" (%d%c)</td></tr>", n->bk->pax[n->pi].age, n->bk->pax[n->pi].gender);
            }
            S("</table>");
        }
        S("</div><div class=\"tbl\"><h3>Waiting list &mdash; FIFO queue (front &rarr; rear)</h3>");
        if (iv == NULL || iv->wfront == NULL) {
            S("<p class=\"muted\">front = rear = NULL (queue is empty)</p>");
        } else {
            S("<table><tr><th>Position</th><th>PNR</th><th>Passenger</th></tr>");
            for (n = iv->wfront; n != NULL; n = n->next) {
                P("<tr><td><span class=\"tag wl\">WL %d%s</span></td><td><a href=\"/ticket?pnr=%s\">%s</a></td><td>",
                  n->bk->pax[n->pi].seat, n == iv->wfront ? " (front)" : n == iv->wrear ? " (rear)" : "",
                  n->bk->pnr, n->bk->pnr);
                E(n->bk->pax[n->pi].name);
                P(" (%d%c)</td></tr>", n->bk->pax[n->pi].age, n->bk->pax[n->pi].gender);
            }
            S("</table>");
        }
        S("</div></div><h3>Seat map</h3>");
        seat_map(a, res, t, ci, date, NULL);
        S("</div>");
    }
    page_close(res);
}

/* ================================================================== */
/* Router                                                              */
/* ================================================================== */

void handle_request(App *a, Request *req, Response *res) {
    const char *p = req->path;
    int get = is_get(req);
    int post = is_post(req);

    if (!get && !post) {
        error_page(a, req, res, 405, "Not allowed", "This kind of request is not supported.");
    } else if (strcmp(p, "/favicon.ico") == 0) {
        res->status = 204;
    } else if (strcmp(p, "/") == 0 && get) {
        page_home(a, req, res);
    } else if (strcmp(p, "/search") == 0 && get) {
        page_search(a, req, res);
    } else if (strcmp(p, "/trains") == 0 && get) {
        page_trains(a, req, res);
    } else if (strcmp(p, "/book") == 0) {
        page_book(a, req, res);
    } else if (strcmp(p, "/ticket") == 0 && get) {
        page_ticket(a, req, res);
    } else if (strcmp(p, "/pnr") == 0 && get) {
        page_pnr(a, req, res);
    } else if (strcmp(p, "/mybookings") == 0 && get) {
        page_mybookings(a, req, res);
    } else if (strcmp(p, "/cancel") == 0) {
        page_cancel(a, req, res);
    } else if (strcmp(p, "/login") == 0) {
        page_login(a, req, res, 0);
    } else if (strcmp(p, "/register") == 0) {
        page_login(a, req, res, 1);
    } else if (strcmp(p, "/logout") == 0 && post) {
        page_logout(a, req, res);
    } else if (strcmp(p, "/account") == 0) {
        page_account(a, req, res);
    } else if (strcmp(p, "/admin") == 0 && get) {
        page_admin(a, req, res);
    } else if (strcmp(p, "/admin/toggle") == 0 && post) {
        page_admin_toggle(a, req, res);
    } else if (strcmp(p, "/admin/train") == 0) {
        page_admin_train(a, req, res);
    } else if (strcmp(p, "/admin/chart") == 0 && get) {
        page_admin_chart(a, req, res);
    } else {
        error_page(a, req, res, 404, "Page not found", "That page does not exist on this site.");
    }
}
