/*
 * rail.c - Timetable, seat inventory, booking and cancellation logic.
 *
 * Every (train, date, class) has an Inventory node holding:
 *   confirmed : singly linked list of passengers sorted by seat number
 *   waiting   : FIFO queue of passengers (first come, first promoted)
 *
 * When a confirmed passenger cancels, the passenger at the FRONT of the
 * waiting queue is dequeued and given the freed seat.
 */
#include "rail.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Lifecycle                                                           */
/* ------------------------------------------------------------------ */

void rail_init(App *app) {
    int i;
    app->ntrains = 0;
    app->bk_head = NULL;
    app->bk_tail = NULL;
    app->nbookings = 0;
    app->inv = NULL;
    app->next_pnr = 4210000001UL;
    app->nusers = 0;
    for (i = 0; i < MAX_SESSIONS; i++) {
        app->sessions[i].user = -1;
        app->sessions[i].token[0] = '\0';
    }
}

static void free_nodes(SeatNode *n) {
    while (n != NULL) {
        SeatNode *next = n->next;
        free(n);
        n = next;
    }
}

void rail_free(App *app) {
    Inventory *iv = app->inv;
    Booking *b = app->bk_head;

    while (iv != NULL) {
        Inventory *next = iv->next;
        free_nodes(iv->confirmed);
        free_nodes(iv->wfront);
        free(iv);
        iv = next;
    }
    while (b != NULL) {
        Booking *next = b->next;
        free(b);
        b = next;
    }
    app->inv = NULL;
    app->bk_head = app->bk_tail = NULL;
    app->nbookings = 0;
}

/* ------------------------------------------------------------------ */
/* Classes & seats                                                     */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *code;
    const char *label;
    const char *coach;    /* coach prefix, e.g. S1, B1 */
    int coach_size;
    int cancel_fee;       /* flat fee when cancelled > 48 h before */
    const char *berths;   /* berth pattern, 2 chars per seat       */
} ClassDef;

static const ClassDef CLASS_DEFS[] = {
    {"1A", "First AC (1A)",      "H", 8,  240, "LBUBLBUB"},
    {"2A", "AC 2 Tier (2A)",     "A", 12, 200, "LBUBLBUBSLSU"},
    {"3A", "AC 3 Tier (3A)",     "B", 16, 180, "LBMBUBLBMBUBSLSU"},
    {"SL", "Sleeper (SL)",       "S", 24, 120, "LBMBUBLBMBUBSLSU"},
    {"CC", "AC Chair Car (CC)",  "C", 20, 180, "WSASASMSWS"},
    {"2S", "Second Sitting (2S)","D", 30, 60,  "WSMSASASMSWS"}
};
#define NUM_CLASS_DEFS ((int)(sizeof(CLASS_DEFS) / sizeof(CLASS_DEFS[0])))

static const ClassDef *class_def(const char *code) {
    int i;
    for (i = 0; i < NUM_CLASS_DEFS; i++) {
        if (strcmp(CLASS_DEFS[i].code, code) == 0) {
            return &CLASS_DEFS[i];
        }
    }
    return NULL;
}

int class_is_known(const char *code) {
    return code != NULL && class_def(code) != NULL;
}

const char *class_label(const char *code) {
    const ClassDef *d = class_def(code);
    return d ? d->label : code;
}

/* Seat 14 of SL -> "S1 / 14 / UB" (coach / berth no. / berth type) */
void seat_label(const char *cls, int seat, char *out, size_t n) {
    const ClassDef *d = class_def(cls);
    if (d == NULL || seat < 1) {
        snprintf(out, n, "%d", seat);
        return;
    }
    {
        int coach = (seat - 1) / d->coach_size + 1;
        int berth = (seat - 1) % d->coach_size + 1;
        int plen = (int)strlen(d->berths) / 2;
        int bi = (berth - 1) % plen;
        snprintf(out, n, "%s%d / %d / %c%c", d->coach, coach, berth,
                 d->berths[bi * 2], d->berths[bi * 2 + 1]);
    }
}

/* ------------------------------------------------------------------ */
/* Timetable                                                           */
/* ------------------------------------------------------------------ */

Train *rail_find_train(App *app, const char *number) {
    int i;
    if (number == NULL) {
        return NULL;
    }
    for (i = 0; i < app->ntrains; i++) {
        if (strcmp(app->trains[i].number, number) == 0) {
            return &app->trains[i];
        }
    }
    return NULL;
}

int train_class_index(const Train *t, const char *code) {
    int i;
    if (t == NULL || code == NULL) {
        return -1;
    }
    for (i = 0; i < t->ncls; i++) {
        if (strcmp(t->cls[i].code, code) == 0) {
            return i;
        }
    }
    return -1;
}

int train_runs_on(const Train *t, const char *date) {
    int wd = date_weekday(date);
    return wd >= 0 && t->days[wd] == '1';
}

int journey_minutes(const Train *t) {
    int d = 0;
    int a = 0;
    time_parse_hhmm(t->dep, &d);
    time_parse_hhmm(t->arr, &a);
    return (a > d) ? a - d : a + 1440 - d;
}

static int valid_place(const char *s) {
    size_t n = strlen(s);
    if (n < 2 || n >= 32) {
        return 0;
    }
    for (; *s != '\0'; s++) {
        if (!isalpha((unsigned char)*s) && *s != ' ' && *s != '.' && *s != '-') {
            return 0;
        }
    }
    return 1;
}

int rail_add_train(App *app, const Train *t, char *err, size_t errn) {
    int i;
    int j;

    if (app->ntrains >= MAX_TRAINS) {
        snprintf(err, errn, "Timetable is full (maximum %d trains).", MAX_TRAINS);
        return -1;
    }
    if (strlen(t->number) != 5 || strspn(t->number, "0123456789") != 5) {
        snprintf(err, errn, "Train number must be exactly 5 digits.");
        return -1;
    }
    if (rail_find_train(app, t->number) != NULL) {
        snprintf(err, errn, "Train %s already exists.", t->number);
        return -1;
    }
    if (strlen(t->name) < 3 || strchr(t->name, '|') != NULL || str_has_ctrl(t->name)) {
        snprintf(err, errn, "Enter a train name of at least 3 characters.");
        return -1;
    }
    if (!valid_place(t->from) || !valid_place(t->to)) {
        snprintf(err, errn, "Station names may contain only letters, spaces, '.' and '-'.");
        return -1;
    }
    if (str_ieq(t->from, t->to)) {
        snprintf(err, errn, "Source and destination must be different.");
        return -1;
    }
    if (!time_parse_hhmm(t->dep, NULL) || !time_parse_hhmm(t->arr, NULL) ||
        strcmp(t->dep, t->arr) == 0) {
        snprintf(err, errn, "Enter valid, different departure and arrival times (HH:MM).");
        return -1;
    }
    if (t->distance < 1 || t->distance > 5000) {
        snprintf(err, errn, "Distance must be between 1 and 5000 km.");
        return -1;
    }
    if (strlen(t->days) != 7 || strspn(t->days, "01") != 7 || strchr(t->days, '1') == NULL) {
        snprintf(err, errn, "Select at least one running day.");
        return -1;
    }
    if (t->ncls < 1 || t->ncls > MAX_CLASSES) {
        snprintf(err, errn, "Add between 1 and %d travel classes.", MAX_CLASSES);
        return -1;
    }
    for (i = 0; i < t->ncls; i++) {
        if (!class_is_known(t->cls[i].code)) {
            snprintf(err, errn, "Unknown class code.");
            return -1;
        }
        if (t->cls[i].seats < 1 || t->cls[i].seats > 500 ||
            t->cls[i].fare < 1 || t->cls[i].fare > 50000) {
            snprintf(err, errn, "Class %s: seats must be 1-500 and fare 1-50000.", t->cls[i].code);
            return -1;
        }
        for (j = 0; j < i; j++) {
            if (strcmp(t->cls[i].code, t->cls[j].code) == 0) {
                snprintf(err, errn, "Class %s is listed twice.", t->cls[i].code);
                return -1;
            }
        }
    }
    app->trains[app->ntrains++] = *t;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Inventory: confirmed list + waiting queue                           */
/* ------------------------------------------------------------------ */

Inventory *rail_inventory(App *app, const char *train, const char *date,
                          const char *cls, int create) {
    Inventory *iv;
    for (iv = app->inv; iv != NULL; iv = iv->next) {
        if (strcmp(iv->train, train) == 0 && strcmp(iv->date, date) == 0 &&
            strcmp(iv->cls, cls) == 0) {
            return iv;
        }
    }
    if (!create) {
        return NULL;
    }
    iv = (Inventory *)calloc(1, sizeof(Inventory));
    if (iv == NULL) {
        return NULL;
    }
    str_copy(iv->train, sizeof(iv->train), train);
    str_copy(iv->date, sizeof(iv->date), date);
    str_copy(iv->cls, sizeof(iv->cls), cls);
    iv->next = app->inv;          /* insert at head of inventory list */
    app->inv = iv;
    return iv;
}

/* ------------------------------------------------------------------ */
/* Counter (pre-sold) bookings                                         */
/*                                                                     */
/* Real trains are never empty: many berths are sold at station        */
/* counters. We model that with a repeatable demand function, so every */
/* train/date/class has a realistic, stable set of already-sold        */
/* berths without storing millions of fake passengers.                 */
/* ------------------------------------------------------------------ */

static unsigned long mix_hash(const char *a, const char *b, const char *c, int n) {
    unsigned long h = 2166136261UL;
    const char *parts[3];
    int i;
    parts[0] = a;
    parts[1] = b;
    parts[2] = c;
    for (i = 0; i < 3; i++) {
        const char *p;
        for (p = parts[i]; *p != '\0'; p++) {
            h = (h ^ (unsigned char)*p) * 16777619UL;
        }
        h = (h ^ '|') * 16777619UL;
    }
    h ^= (unsigned long)n * 2654435761UL;
    h ^= h >> 15;
    h *= 2246822519UL;
    h ^= h >> 13;
    return h & 0xFFFFFFFFUL;
}

/* Fraction (0..1) of a class already sold at counters on this date */
static double presold_fill(const Train *t, int ci, const char *date) {
    const char *code = t->cls[ci].code;
    double fill;
    int wd = date_weekday(date);
    int day = 0;
    double noise = (mix_hash(t->number, date, code, 0) % 1000) / 1000.0;
    double popularity = (mix_hash(t->number, "", code, 7) % 1000) / 1000.0;

    if (t->number[0] == '1' && t->number[1] == '0') {
        return 0.0;                   /* 10xxx demo trains start empty */
    }
    if (strcmp(code, "SL") == 0 || strcmp(code, "2S") == 0) fill = 0.58;
    else if (strcmp(code, "3A") == 0 || strcmp(code, "CC") == 0) fill = 0.52;
    else if (strcmp(code, "2A") == 0) fill = 0.42;
    else fill = 0.34;
    if (wd == 4 || wd == 5 || wd == 6) {
        fill += 0.22;                 /* Fri / Sat / Sun rush */
    }
    if (sscanf(date + 8, "%2d", &day) == 1 && (day <= 3 || day >= 28)) {
        fill += 0.06;                 /* month-end travel */
    }
    fill += (popularity - 0.5) * 0.24 + (noise - 0.5) * 0.40;
    if (fill < 0.0) fill = 0.0;
    if (fill > 1.0) fill = 1.0;
    return fill;
}

int rail_seat_presold(const Train *t, int ci, const char *date, int seat) {
    double fill = presold_fill(t, ci, date);
    if (fill <= 0.0) {
        return 0;
    }
    return (mix_hash(t->number, date, t->cls[ci].code, seat) % 10000) < (unsigned long)(fill * 10000);
}

int rail_presold_count(const Train *t, int ci, const char *date) {
    int s;
    int n = 0;
    for (s = 1; s <= t->cls[ci].seats; s++) {
        n += rail_seat_presold(t, ci, date, s);
    }
    return n;
}

int rail_free_seats(App *app, const Train *t, int ci, const char *date) {
    Inventory *iv = rail_inventory(app, t->number, date, t->cls[ci].code, 0);
    return t->cls[ci].seats - rail_presold_count(t, ci, date) - (iv ? iv->ccount : 0);
}

int rail_wl_count(App *app, const Train *t, int ci, const char *date) {
    Inventory *iv = rail_inventory(app, t->number, date, t->cls[ci].code, 0);
    return iv ? iv->wcount : 0;
}

#define NODE_SEAT(n) ((n)->bk->pax[(n)->pi].seat)

/*
 * Lowest berth that is neither in the (sorted) confirmed list nor sold at a
 * counter. One pass: the list pointer only moves forward. Returns 0 if full.
 */
static int lowest_free_seat(const Train *t, int ci, const Inventory *iv) {
    const SeatNode *n = iv->confirmed;
    int s;
    for (s = 1; s <= t->cls[ci].seats; s++) {
        while (n != NULL && NODE_SEAT(n) < s) {
            n = n->next;
        }
        if (n != NULL && NODE_SEAT(n) == s) {
            continue;
        }
        if (!rail_seat_presold(t, ci, iv->date, s)) {
            return s;
        }
    }
    return 0;
}

static int seat_taken(const Inventory *iv, int seat) {
    const SeatNode *n;
    for (n = iv->confirmed; n != NULL; n = n->next) {
        if (NODE_SEAT(n) == seat) {
            return 1;
        }
    }
    return 0;
}

/* Insert node into the confirmed list keeping it sorted by seat number */
static void confirmed_insert(Inventory *iv, SeatNode *node) {
    int seat = NODE_SEAT(node);
    if (iv->confirmed == NULL || seat < NODE_SEAT(iv->confirmed)) {
        node->next = iv->confirmed;
        iv->confirmed = node;
    } else {
        SeatNode *cur = iv->confirmed;
        while (cur->next != NULL && NODE_SEAT(cur->next) < seat) {
            cur = cur->next;
        }
        node->next = cur->next;
        cur->next = node;
    }
    iv->ccount++;
}

/* Unlink the node belonging to (b, pi) from the confirmed list */
static SeatNode *confirmed_remove(Inventory *iv, const Booking *b, int pi) {
    SeatNode *prev = NULL;
    SeatNode *cur = iv->confirmed;
    while (cur != NULL) {
        if (cur->bk == b && cur->pi == pi) {
            if (prev == NULL) {
                iv->confirmed = cur->next;
            } else {
                prev->next = cur->next;
            }
            cur->next = NULL;
            iv->ccount--;
            return cur;
        }
        prev = cur;
        cur = cur->next;
    }
    return NULL;
}

/* FIFO enqueue at rear */
static void waiting_enqueue(Inventory *iv, SeatNode *node) {
    node->next = NULL;
    if (iv->wrear == NULL) {
        iv->wfront = node;
        iv->wrear = node;
    } else {
        iv->wrear->next = node;
        iv->wrear = node;
    }
    iv->wcount++;
}

/* FIFO dequeue from front */
static SeatNode *waiting_dequeue(Inventory *iv) {
    SeatNode *first = iv->wfront;
    if (first == NULL) {
        return NULL;
    }
    iv->wfront = first->next;
    if (iv->wfront == NULL) {
        iv->wrear = NULL;
    }
    first->next = NULL;
    iv->wcount--;
    return first;
}

/* Remove a passenger from anywhere in the queue (cancellation of a WL ticket) */
static SeatNode *waiting_remove(Inventory *iv, const Booking *b, int pi) {
    SeatNode *prev = NULL;
    SeatNode *cur = iv->wfront;
    while (cur != NULL) {
        if (cur->bk == b && cur->pi == pi) {
            if (prev == NULL) {
                iv->wfront = cur->next;
            } else {
                prev->next = cur->next;
            }
            if (cur == iv->wrear) {
                iv->wrear = prev;
            }
            cur->next = NULL;
            iv->wcount--;
            return cur;
        }
        prev = cur;
        cur = cur->next;
    }
    return NULL;
}

/* Renumber WL positions 1, 2, 3 ... from front to rear */
static void waiting_reindex(Inventory *iv) {
    SeatNode *n;
    int pos = 1;
    for (n = iv->wfront; n != NULL; n = n->next) {
        n->bk->pax[n->pi].seat = pos++;
    }
}

static SeatNode *new_node(Booking *b, int pi) {
    SeatNode *n = (SeatNode *)malloc(sizeof(SeatNode));
    if (n != NULL) {
        n->bk = b;
        n->pi = pi;
        n->next = NULL;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Validation                                                          */
/* ------------------------------------------------------------------ */

int valid_person_name(const char *s) {
    size_t n = strlen(s);
    int letters = 0;
    if (n < 2 || n > 40) {
        return 0;
    }
    for (; *s != '\0'; s++) {
        if (isalpha((unsigned char)*s)) {
            letters++;
        } else if (*s != ' ' && *s != '.' && *s != '\'' && *s != '-') {
            return 0;
        }
    }
    return letters >= 2;
}

int valid_gender(const char *s, char *out) {
    if (s == NULL || strlen(s) != 1 || strchr("MFO", s[0]) == NULL) {
        return 0;
    }
    if (out != NULL) {
        *out = s[0];
    }
    return 1;
}

int rail_check_journey(App *app, const Train *t, const char *date, char *err, size_t errn) {
    char today[11];
    int ahead;
    (void)app;

    if (t == NULL || !t->active) {
        snprintf(err, errn, "This train is not available for booking.");
        return 0;
    }
    if (!date_parse(date, NULL)) {
        snprintf(err, errn, "Please choose a valid journey date.");
        return 0;
    }
    date_today(today);
    ahead = date_diff_days(today, date);
    if (ahead < 0) {
        snprintf(err, errn, "The journey date is in the past.");
        return 0;
    }
    if (ahead > BOOKING_WINDOW_DAYS) {
        snprintf(err, errn, "Booking opens only %d days before the journey.", BOOKING_WINDOW_DAYS);
        return 0;
    }
    if (!train_runs_on(t, date)) {
        snprintf(err, errn, "Train %s does not run on the selected day.", t->number);
        return 0;
    }
    if (hours_until(date, t->dep) <= 0) {
        snprintf(err, errn, "This train has already departed on the selected date.");
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Booking                                                             */
/* ------------------------------------------------------------------ */

Booking *rail_find_booking(App *app, const char *pnr) {
    Booking *b;
    if (pnr == NULL) {
        return NULL;
    }
    for (b = app->bk_head; b != NULL; b = b->next) {
        if (strcmp(b->pnr, pnr) == 0) {
            return b;
        }
    }
    return NULL;
}

static void append_booking(App *app, Booking *b) {
    b->next = NULL;
    if (app->bk_tail == NULL) {
        app->bk_head = b;
    } else {
        app->bk_tail->next = b;
    }
    app->bk_tail = b;
    app->nbookings++;
}

int rail_book(App *app, const char *user, const Train *t, const char *date,
              const char *cls, const Passenger *in, int npax, int only_confirmed,
              Booking **out, char *err, size_t errn) {
    int ci;
    int i;
    int free_seats;
    int wl_free;
    Inventory *iv;
    Booking *b;

    if (!rail_check_journey(app, t, date, err, errn)) {
        return -1;
    }
    ci = train_class_index(t, cls);
    if (ci < 0) {
        snprintf(err, errn, "Class %s is not available on this train.", cls);
        return -1;
    }
    if (npax < 1 || npax > MAX_PAX) {
        snprintf(err, errn, "Add between 1 and %d passengers.", MAX_PAX);
        return -1;
    }
    for (i = 0; i < npax; i++) {
        if (!valid_person_name(in[i].name) || in[i].age < 1 || in[i].age > 120 ||
            strchr("MFO", in[i].gender) == NULL || in[i].gender == '\0') {
            snprintf(err, errn, "Passenger %d has invalid details.", i + 1);
            return -1;
        }
    }

    iv = rail_inventory(app, t->number, date, cls, 1);
    if (iv == NULL) {
        snprintf(err, errn, "Out of memory.");
        return -1;
    }
    free_seats = rail_free_seats(app, t, ci, date);
    wl_free = WL_LIMIT - iv->wcount;

    if (only_confirmed && free_seats < npax) {
        snprintf(err, errn,
                 "Only %d confirmed berth(s) left in %s. Untick \"confirmed berths only\" "
                 "to accept waiting-list tickets.", free_seats > 0 ? free_seats : 0, cls);
        return -1;
    }
    if (free_seats + wl_free < npax) {
        snprintf(err, errn, "Not enough berths or waiting-list slots left in %s (REGRET).", cls);
        return -1;
    }

    b = (Booking *)calloc(1, sizeof(Booking));
    if (b == NULL) {
        snprintf(err, errn, "Out of memory.");
        return -1;
    }
    snprintf(b->pnr, sizeof(b->pnr), "%lu", app->next_pnr++);
    str_copy(b->user, sizeof(b->user), user);
    str_copy(b->train, sizeof(b->train), t->number);
    str_copy(b->date, sizeof(b->date), date);
    str_copy(b->cls, sizeof(b->cls), cls);
    b->npax = npax;
    b->fare_each = t->cls[ci].fare;
    b->booked_at = (long)time(NULL);

    for (i = 0; i < npax; i++) {
        Passenger *p = &b->pax[i];
        SeatNode *node = new_node(b, i);
        int seat;

        *p = in[i];
        p->refund = 0;
        if (node == NULL) {
            p->status = PAX_CAN;
            continue;
        }
        seat = lowest_free_seat(t, ci, iv);
        if (seat > 0) {
            p->status = PAX_CNF;
            p->seat = seat;
            confirmed_insert(iv, node);
        } else {
            p->status = PAX_WL;
            waiting_enqueue(iv, node);
            p->seat = iv->wcount;
        }
        p->bk_status = p->status;
        p->bk_no = p->seat;
    }
    append_booking(app, b);
    if (out != NULL) {
        *out = b;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Cancellation & refunds                                              */
/* ------------------------------------------------------------------ */

double booking_hours_left(App *app, const Booking *b) {
    Train *t = rail_find_train(app, b->train);
    return hours_until(b->date, t ? t->dep : "00:00");
}

/*
 * Refund rules (per passenger):
 *   Waiting list           : fare minus Rs 60 clerkage
 *   Confirmed, > 48 h left : fare minus flat class fee
 *   Confirmed, 12-48 h     : 75 % of fare
 *   Confirmed,  4-12 h     : 50 % of fare
 *   Confirmed, < 4 h       : no refund
 */
int rail_refund_for(App *app, const Booking *b, int pi) {
    const Passenger *p = &b->pax[pi];
    double h = booking_hours_left(app, b);
    const ClassDef *d = class_def(b->cls);
    int fare = b->fare_each;
    int r;

    if (p->status == PAX_WL) {
        r = fare - 60;
    } else if (p->status == PAX_CNF) {
        if (h > 48) {
            r = fare - (d ? d->cancel_fee : 120);
        } else if (h > 12) {
            r = fare * 75 / 100;
        } else if (h > 4) {
            r = fare / 2;
        } else {
            r = 0;
        }
    } else {
        r = 0;
    }
    return r < 0 ? 0 : r;
}

static void cancel_one(App *app, Inventory *iv, Booking *b, int pi, int capacity) {
    Passenger *p = &b->pax[pi];
    p->refund = rail_refund_for(app, b, pi);

    if (p->status == PAX_WL) {
        SeatNode *n = waiting_remove(iv, b, pi);
        free(n);
        p->status = PAX_CAN;
        waiting_reindex(iv);
    } else if (p->status == PAX_CNF) {
        int freed = p->seat;
        SeatNode *n = confirmed_remove(iv, b, pi);
        SeatNode *promoted;
        free(n);
        p->status = PAX_CAN;

        /* Give the freed berth to the first passenger in the waiting queue */
        if (freed <= capacity) {
            promoted = waiting_dequeue(iv);
            if (promoted != NULL) {
                Passenger *q = &promoted->bk->pax[promoted->pi];
                q->status = PAX_CNF;
                q->seat = freed;
                confirmed_insert(iv, promoted);
                waiting_reindex(iv);
            }
        }
    }
}

int rail_cancel(App *app, Booking *b, const int selected[MAX_PAX], char *err, size_t errn) {
    Train *t = rail_find_train(app, b->train);
    Inventory *iv = rail_inventory(app, b->train, b->date, b->cls, 0);
    int capacity = 0;
    int count = 0;
    int i;

    if (iv == NULL) {
        snprintf(err, errn, "Seat inventory for this ticket was not found.");
        return -1;
    }
    if (booking_hours_left(app, b) <= 0) {
        snprintf(err, errn, "The train has already departed; this ticket can no longer be cancelled.");
        return -1;
    }
    if (t != NULL) {
        int ci = train_class_index(t, b->cls);
        capacity = ci >= 0 ? t->cls[ci].seats : 0;
    }
    /* Waiting-list passengers first so they are not promoted and then cancelled */
    for (i = 0; i < b->npax; i++) {
        if (selected[i] && b->pax[i].status == PAX_WL) {
            cancel_one(app, iv, b, i, capacity);
            count++;
        }
    }
    for (i = 0; i < b->npax; i++) {
        if (selected[i] && b->pax[i].status == PAX_CNF) {
            cancel_one(app, iv, b, i, capacity);
            count++;
        }
    }
    if (count == 0) {
        snprintf(err, errn, "Select at least one passenger who is not already cancelled.");
        return -1;
    }
    return count;
}

int booking_active_pax(const Booking *b) {
    int i;
    int n = 0;
    for (i = 0; i < b->npax; i++) {
        if (b->pax[i].status != PAX_CAN) {
            n++;
        }
    }
    return n;
}

int booking_refund_total(const Booking *b) {
    int i;
    int r = 0;
    for (i = 0; i < b->npax; i++) {
        r += b->pax[i].refund;
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* Rebuilding the in-memory structures from saved files               */
/* ------------------------------------------------------------------ */

void rail_attach_loaded(App *app, Booking *b) {
    Inventory *iv;
    const Train *t = rail_find_train(app, b->train);
    int ci = train_class_index(t, b->cls);
    int i;

    append_booking(app, b);
    iv = rail_inventory(app, b->train, b->date, b->cls, 1);
    if (iv == NULL) {
        return;
    }
    for (i = 0; i < b->npax; i++) {
        if (b->pax[i].status == PAX_CNF) {
            SeatNode *n;
            if (b->pax[i].seat < 1 || seat_taken(iv, b->pax[i].seat) ||
                (ci >= 0 && rail_seat_presold(t, ci, b->date, b->pax[i].seat))) {
                b->pax[i].status = PAX_WL;    /* conflicting seat -> back to WL */
                b->pax[i].seat = 1000;
                continue;
            }
            n = new_node(b, i);
            if (n != NULL) {
                confirmed_insert(iv, n);
            }
        }
    }
}

typedef struct {
    Booking *b;
    int pi;
    int pos;
    long seq;
} WlEntry;

static int wl_cmp(const void *a, const void *b) {
    const WlEntry *x = (const WlEntry *)a;
    const WlEntry *y = (const WlEntry *)b;
    if (x->pos != y->pos) {
        return x->pos < y->pos ? -1 : 1;
    }
    return x->seq < y->seq ? -1 : (x->seq > y->seq);
}

/* Enqueue saved waiting-list passengers in their original queue order */
void rail_finish_load(App *app) {
    Booking *b;
    WlEntry *list;
    int n = 0;
    int cap = 0;
    int i;
    long seq = 0;
    Inventory *iv;

    for (b = app->bk_head; b != NULL; b = b->next) {
        for (i = 0; i < b->npax; i++) {
            if (b->pax[i].status == PAX_WL) {
                cap++;
            }
        }
    }
    if (cap > 0) {
        list = (WlEntry *)malloc(sizeof(WlEntry) * (size_t)cap);
        if (list != NULL) {
            for (b = app->bk_head; b != NULL; b = b->next) {
                for (i = 0; i < b->npax; i++) {
                    if (b->pax[i].status == PAX_WL) {
                        list[n].b = b;
                        list[n].pi = i;
                        list[n].pos = b->pax[i].seat;
                        list[n].seq = seq++;
                        n++;
                    }
                }
            }
            qsort(list, (size_t)n, sizeof(WlEntry), wl_cmp);
            for (i = 0; i < n; i++) {
                SeatNode *node;
                iv = rail_inventory(app, list[i].b->train, list[i].b->date, list[i].b->cls, 1);
                node = iv ? new_node(list[i].b, list[i].pi) : NULL;
                if (node != NULL) {
                    waiting_enqueue(iv, node);
                }
            }
            free(list);
        }
    }
    for (iv = app->inv; iv != NULL; iv = iv->next) {
        waiting_reindex(iv);
    }
}
