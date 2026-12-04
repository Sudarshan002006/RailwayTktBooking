/*
 * db.c - PostgreSQL storage through libpq (the official C client library).
 *
 * The program still works on its in-memory linked lists and queues. This
 * file only loads them at start-up and saves changes afterwards. To keep the
 * site fast, db_save() remembers a fingerprint of every row it has written
 * and sends only the rows that changed, all in one transaction (one network
 * round trip per save).
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "db.h"
#include "auth.h"
#include "rail.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef USE_PG

/* Built without database support (e.g. a plain local build): use text files. */
int db_open(void) {
    const char *url = getenv("DATABASE_URL");
    if (url != NULL && url[0] != '\0') {
        printf("Note: DATABASE_URL is set but this build has no database support "
               "(compile with -DUSE_PG and -lpq). Using the data/ text files instead.\n");
    }
    return 0;
}
int db_load(App *app) { (void)app; return -1; }
int db_save(App *app) { (void)app; return -1; }
void db_close(void) {}

#else  /* USE_PG */

#include <libpq-fe.h>

static PGconn *g_conn = NULL;

/* Fingerprints of what is already stored, so unchanged rows are skipped */
static unsigned long g_train_fp[MAX_TRAINS];
static unsigned long g_user_fp[MAX_USERS];
static unsigned long *g_book_fp = NULL;
static int g_book_cap = 0;
static unsigned long g_session_fp = 0;
static unsigned long g_next_pnr = 0;

static unsigned long fnv(const char *s, size_t n) {
    unsigned long h = 2166136261UL;
    size_t i;
    for (i = 0; i < n; i++) {
        h = (h ^ (unsigned char)s[i]) * 16777619UL;
    }
    h &= 0xFFFFFFFFUL;
    return h != 0 ? h : 1;      /* 0 means "never stored" */
}

static int run(const char *sql) {
    PGresult *r;
    ExecStatusType st;
    int ok;

    if (PQstatus(g_conn) != CONNECTION_OK) {
        PQreset(g_conn);                    /* the connection dropped: reconnect */
        if (PQstatus(g_conn) != CONNECTION_OK) {
            fprintf(stderr, "Database unreachable: %s", PQerrorMessage(g_conn));
            return 0;
        }
    }
    r = PQexec(g_conn, sql);
    st = PQresultStatus(r);
    ok = (st == PGRES_COMMAND_OK || st == PGRES_TUPLES_OK);
    if (!ok) {
        fprintf(stderr, "Database error: %s", PQerrorMessage(g_conn));
        PQclear(PQexec(g_conn, "ROLLBACK"));
    }
    PQclear(r);
    return ok;
}

/* Appends a safely quoted SQL string literal */
static void lit(StrBuf *b, const char *s) {
    char *e = PQescapeLiteral(g_conn, s, strlen(s));
    sb_puts(b, e != NULL ? e : "''");
    if (e != NULL) {
        PQfreemem(e);
    }
}

int db_open(void) {
    const char *url = getenv("DATABASE_URL");
    if (url == NULL || url[0] == '\0') {
        return 0;
    }
    g_conn = PQconnectdb(url);
    if (PQstatus(g_conn) != CONNECTION_OK) {
        fprintf(stderr, "Could not connect to the database: %s", PQerrorMessage(g_conn));
        fprintf(stderr, "Falling back to the data/ text files.\n");
        PQfinish(g_conn);
        g_conn = NULL;
        return 0;
    }
    if (!run("SET client_min_messages = warning") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_trains ("
             "number text PRIMARY KEY, ord integer NOT NULL, name text NOT NULL, origin text NOT NULL,"
             "destination text NOT NULL, dep text NOT NULL, arr text NOT NULL, distance integer NOT NULL,"
             "days text NOT NULL, active integer NOT NULL, classes text NOT NULL)") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_users ("
             "username text PRIMARY KEY, ord integer NOT NULL, fullname text NOT NULL, salt text NOT NULL,"
             "hash text NOT NULL, is_admin integer NOT NULL, created bigint NOT NULL)") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_sessions ("
             "token text PRIMARY KEY, username text NOT NULL, expires bigint NOT NULL)") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_bookings ("
             "pnr text PRIMARY KEY, ord integer NOT NULL, username text NOT NULL, train text NOT NULL,"
             "journey_date text NOT NULL, class text NOT NULL, fare_each integer NOT NULL, booked_at bigint NOT NULL)") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_passengers ("
             "pnr text NOT NULL REFERENCES railtkt_bookings(pnr) ON DELETE CASCADE, idx integer NOT NULL,"
             "name text NOT NULL, age integer NOT NULL, gender text NOT NULL, status integer NOT NULL,"
             "seat integer NOT NULL, bk_status integer NOT NULL, bk_no integer NOT NULL, refund integer NOT NULL,"
             "PRIMARY KEY (pnr, idx))") ||
        !run("CREATE TABLE IF NOT EXISTS railtkt_meta (key text PRIMARY KEY, value text NOT NULL)")) {
        fprintf(stderr, "Could not prepare the database tables. Falling back to the data/ text files.\n");
        PQfinish(g_conn);
        g_conn = NULL;
        return 0;
    }
    printf("Database connected (PostgreSQL %d).\n", PQserverVersion(g_conn) / 10000);
    return 1;
}

void db_close(void) {
    if (g_conn != NULL) {
        PQfinish(g_conn);
        g_conn = NULL;
    }
    free(g_book_fp);
    g_book_fp = NULL;
    g_book_cap = 0;
}

/* ------------------------------------------------------------------ */
/* SQL for one row of each kind (also used to fingerprint the row)     */
/* ------------------------------------------------------------------ */

static void sql_train(StrBuf *q, const Train *t, int ord) {
    int j;
    StrBuf cls;
    sb_init(&cls, 64);
    for (j = 0; j < t->ncls; j++) {
        sb_printf(&cls, "%s%s:%d:%d", j ? "," : "", t->cls[j].code, t->cls[j].seats, t->cls[j].fare);
    }
    sb_puts(q, "INSERT INTO railtkt_trains(number,ord,name,origin,destination,dep,arr,distance,days,active,classes) VALUES(");
    lit(q, t->number);
    sb_printf(q, ",%d,", ord);
    lit(q, t->name);   sb_puts(q, ",");
    lit(q, t->from);   sb_puts(q, ",");
    lit(q, t->to);     sb_puts(q, ",");
    lit(q, t->dep);    sb_puts(q, ",");
    lit(q, t->arr);
    sb_printf(q, ",%d,", t->distance);
    lit(q, t->days);
    sb_printf(q, ",%d,", t->active);
    lit(q, cls.error ? "" : cls.data);
    sb_puts(q, ") ON CONFLICT (number) DO UPDATE SET ord=EXCLUDED.ord,name=EXCLUDED.name,origin=EXCLUDED.origin,"
               "destination=EXCLUDED.destination,dep=EXCLUDED.dep,arr=EXCLUDED.arr,distance=EXCLUDED.distance,"
               "days=EXCLUDED.days,active=EXCLUDED.active,classes=EXCLUDED.classes;\n");
    sb_free(&cls);
}

static void sql_user(StrBuf *q, const User *u, int ord) {
    sb_puts(q, "INSERT INTO railtkt_users(username,ord,fullname,salt,hash,is_admin,created) VALUES(");
    lit(q, u->username);
    sb_printf(q, ",%d,", ord);
    lit(q, u->fullname); sb_puts(q, ",");
    lit(q, u->salt);     sb_puts(q, ",");
    lit(q, u->hash);
    sb_printf(q, ",%d,%ld) ON CONFLICT (username) DO UPDATE SET ord=EXCLUDED.ord,fullname=EXCLUDED.fullname,"
                 "salt=EXCLUDED.salt,hash=EXCLUDED.hash,is_admin=EXCLUDED.is_admin;\n", u->is_admin, u->created);
}

static void sql_booking(StrBuf *q, const Booking *b, int ord) {
    int j;
    sb_puts(q, "INSERT INTO railtkt_bookings(pnr,ord,username,train,journey_date,class,fare_each,booked_at) VALUES(");
    lit(q, b->pnr);
    sb_printf(q, ",%d,", ord);
    lit(q, b->user);  sb_puts(q, ",");
    lit(q, b->train); sb_puts(q, ",");
    lit(q, b->date);  sb_puts(q, ",");
    lit(q, b->cls);
    sb_printf(q, ",%d,%ld) ON CONFLICT (pnr) DO NOTHING;\nDELETE FROM railtkt_passengers WHERE pnr=", b->fare_each, b->booked_at);
    lit(q, b->pnr);
    sb_puts(q, ";\nINSERT INTO railtkt_passengers(pnr,idx,name,age,gender,status,seat,bk_status,bk_no,refund) VALUES");
    for (j = 0; j < b->npax; j++) {
        const Passenger *p = &b->pax[j];
        char g[2];
        g[0] = p->gender;
        g[1] = '\0';
        sb_puts(q, j ? ",(" : "(");
        lit(q, b->pnr);
        sb_printf(q, ",%d,", j);
        lit(q, p->name);
        sb_printf(q, ",%d,", p->age);
        lit(q, g);
        sb_printf(q, ",%d,%d,%d,%d,%d)", p->status, p->seat, p->bk_status, p->bk_no, p->refund);
    }
    sb_puts(q, ";\n");
}

static void sql_sessions(StrBuf *q, const App *app) {
    int i;
    int n = 0;
    time_t now = time(NULL);
    sb_puts(q, "DELETE FROM railtkt_sessions;\n");
    for (i = 0; i < MAX_SESSIONS; i++) {
        const Session *s = &app->sessions[i];
        if (s->user < 0 || s->user >= app->nusers || s->expires <= now) {
            continue;
        }
        sb_puts(q, n ? ",(" : "INSERT INTO railtkt_sessions(token,username,expires) VALUES(");
        lit(q, s->token);
        sb_puts(q, ",");
        lit(q, app->users[s->user].username);
        sb_printf(q, ",%ld)", (long)(s->expires / 3600));   /* hour precision keeps the fingerprint stable */
        n++;
    }
    if (n > 0) {
        sb_puts(q, ";\n");
    }
}

/* Appends the row's SQL to `all` if its fingerprint changed; returns the new fingerprint */
static unsigned long add_if_changed(StrBuf *all, StrBuf *row, unsigned long old_fp, int *changes) {
    unsigned long fp = row->error ? old_fp : fnv(row->data, row->len);
    if (fp != old_fp && !row->error) {
        sb_putn(all, row->data, row->len);
        (*changes)++;
    }
    row->len = 0;
    if (row->data != NULL) {
        row->data[0] = '\0';
    }
    return fp;
}

/*
 * mode 0: write changed rows to the database.
 * mode 1: only record fingerprints (used right after loading).
 */
static int sync(App *app, int write) {
    StrBuf all;
    StrBuf row;
    unsigned long *new_book_fp;
    unsigned long new_train_fp[MAX_TRAINS];
    static unsigned long new_user_fp[MAX_USERS];
    unsigned long new_session_fp;
    int changes = 0;
    int i;
    int ok = 1;
    Booking *b;

    if (g_conn == NULL) {
        return -1;
    }
    if (app->nbookings > g_book_cap) {
        int cap = app->nbookings + 256;
        unsigned long *p = (unsigned long *)realloc(g_book_fp, sizeof(unsigned long) * (size_t)cap);
        if (p == NULL) {
            return -1;
        }
        memset(p + g_book_cap, 0, sizeof(unsigned long) * (size_t)(cap - g_book_cap));
        g_book_fp = p;
        g_book_cap = cap;
    }
    new_book_fp = (unsigned long *)malloc(sizeof(unsigned long) * (size_t)(app->nbookings + 1));
    if (new_book_fp == NULL || sb_init(&all, 4096) != 0 || sb_init(&row, 1024) != 0) {
        free(new_book_fp);
        return -1;
    }

    sb_puts(&all, "BEGIN;\n");
    for (i = 0; i < app->ntrains; i++) {
        sql_train(&row, &app->trains[i], i);
        new_train_fp[i] = add_if_changed(&all, &row, g_train_fp[i], &changes);
    }
    for (i = 0; i < app->nusers; i++) {
        sql_user(&row, &app->users[i], i);
        new_user_fp[i] = add_if_changed(&all, &row, g_user_fp[i], &changes);
    }
    for (b = app->bk_head, i = 0; b != NULL && i < app->nbookings; b = b->next, i++) {
        sql_booking(&row, b, i);
        new_book_fp[i] = add_if_changed(&all, &row, g_book_fp[i], &changes);
    }
    sql_sessions(&row, app);
    new_session_fp = add_if_changed(&all, &row, g_session_fp, &changes);
    if (app->next_pnr != g_next_pnr) {
        sb_printf(&all, "INSERT INTO railtkt_meta(key,value) VALUES('next_pnr','%lu') "
                        "ON CONFLICT (key) DO UPDATE SET value=EXCLUDED.value;\n", app->next_pnr);
        changes++;
    }
    sb_puts(&all, "COMMIT;");

    if (write && changes > 0) {
        ok = !all.error && run(all.data);
    }
    if (ok) {
        memcpy(g_train_fp, new_train_fp, sizeof(unsigned long) * (size_t)app->ntrains);
        memcpy(g_user_fp, new_user_fp, sizeof(unsigned long) * (size_t)app->nusers);
        memcpy(g_book_fp, new_book_fp, sizeof(unsigned long) * (size_t)app->nbookings);
        g_session_fp = new_session_fp;
        g_next_pnr = app->next_pnr;
    }
    free(new_book_fp);
    sb_free(&all);
    sb_free(&row);
    return ok ? 0 : -1;
}

int db_save(App *app) {
    return sync(app, 1);
}

/* ------------------------------------------------------------------ */
/* Load                                                                */
/* ------------------------------------------------------------------ */

static PGresult *query(const char *sql) {
    PGresult *r = PQexec(g_conn, sql);
    if (PQresultStatus(r) != PGRES_TUPLES_OK) {
        fprintf(stderr, "Database error: %s", PQerrorMessage(g_conn));
        PQclear(r);
        return NULL;
    }
    return r;
}

#define COL(r, row, c) PQgetvalue((r), (row), (c))

int db_load(App *app) {
    PGresult *r;
    int n;
    int i;
    Booking **list = NULL;
    int nlist = 0;

    if (g_conn == NULL) {
        return -1;
    }

    /* Trains */
    r = query("SELECT number,name,origin,destination,dep,arr,distance,days,active,classes FROM railtkt_trains ORDER BY ord");
    if (r == NULL) {
        return -1;
    }
    n = PQntuples(r);
    for (i = 0; i < n; i++) {
        Train t;
        char err[160];
        char classes[160];
        char *tok;
        int active = atoi(COL(r, i, 8));

        memset(&t, 0, sizeof(t));
        str_copy(t.number, sizeof(t.number), COL(r, i, 0));
        str_copy(t.name, sizeof(t.name), COL(r, i, 1));
        str_copy(t.from, sizeof(t.from), COL(r, i, 2));
        str_copy(t.to, sizeof(t.to), COL(r, i, 3));
        str_copy(t.dep, sizeof(t.dep), COL(r, i, 4));
        str_copy(t.arr, sizeof(t.arr), COL(r, i, 5));
        t.distance = atoi(COL(r, i, 6));
        str_copy(t.days, sizeof(t.days), COL(r, i, 7));
        str_copy(classes, sizeof(classes), COL(r, i, 9));
        for (tok = strtok(classes, ","); tok != NULL && t.ncls < MAX_CLASSES; tok = strtok(NULL, ",")) {
            ClassInfo *c = &t.cls[t.ncls];
            char code[8];
            if (sscanf(tok, "%3[^:]:%d:%d", code, &c->seats, &c->fare) == 3) {
                str_copy(c->code, sizeof(c->code), code);
                t.ncls++;
            }
        }
        t.active = 1;
        if (rail_add_train(app, &t, err, sizeof(err)) == 0) {
            app->trains[app->ntrains - 1].active = active;
        } else {
            fprintf(stderr, "Skipping train %s from the database: %s\n", t.number, err);
        }
    }
    PQclear(r);

    /* Users */
    r = query("SELECT username,fullname,salt,hash,is_admin,created FROM railtkt_users ORDER BY ord");
    if (r == NULL) {
        return -1;
    }
    n = PQntuples(r);
    for (i = 0; i < n && app->nusers < MAX_USERS; i++) {
        User *u = &app->users[app->nusers];
        if (strlen(COL(r, i, 3)) != 64 || auth_find_user(app, COL(r, i, 0)) >= 0) {
            continue;
        }
        memset(u, 0, sizeof(*u));
        str_copy(u->username, sizeof(u->username), COL(r, i, 0));
        str_copy(u->fullname, sizeof(u->fullname), COL(r, i, 1));
        str_copy(u->salt, sizeof(u->salt), COL(r, i, 2));
        str_copy(u->hash, sizeof(u->hash), COL(r, i, 3));
        u->is_admin = atoi(COL(r, i, 4)) != 0;
        u->created = strtol(COL(r, i, 5), NULL, 10);
        app->nusers++;
    }
    PQclear(r);

    /* Next PNR counter */
    r = query("SELECT value FROM railtkt_meta WHERE key='next_pnr'");
    if (r == NULL) {
        return -1;
    }
    if (PQntuples(r) == 1) {
        unsigned long v = strtoul(COL(r, 0, 0), NULL, 10);
        if (v > app->next_pnr) {
            app->next_pnr = v;
        }
    }
    PQclear(r);

    /* Bookings, then their passengers */
    r = query("SELECT pnr,username,train,journey_date,class,fare_each,booked_at FROM railtkt_bookings ORDER BY ord");
    if (r == NULL) {
        return -1;
    }
    n = PQntuples(r);
    list = (Booking **)calloc((size_t)n + 1, sizeof(Booking *));
    for (i = 0; i < n && list != NULL; i++) {
        Booking *b = (Booking *)calloc(1, sizeof(Booking));
        if (b == NULL) {
            break;
        }
        str_copy(b->pnr, sizeof(b->pnr), COL(r, i, 0));
        str_copy(b->user, sizeof(b->user), COL(r, i, 1));
        str_copy(b->train, sizeof(b->train), COL(r, i, 2));
        str_copy(b->date, sizeof(b->date), COL(r, i, 3));
        str_copy(b->cls, sizeof(b->cls), COL(r, i, 4));
        b->fare_each = atoi(COL(r, i, 5));
        b->booked_at = strtol(COL(r, i, 6), NULL, 10);
        list[nlist++] = b;
    }
    PQclear(r);

    r = query("SELECT p.pnr,p.name,p.age,p.gender,p.status,p.seat,p.bk_status,p.bk_no,p.refund "
              "FROM railtkt_passengers p JOIN railtkt_bookings b ON b.pnr=p.pnr ORDER BY b.ord,p.idx");
    if (r == NULL) {
        for (i = 0; i < nlist; i++) {
            free(list[i]);
        }
        free(list);
        return -1;
    }
    n = PQntuples(r);
    {
        int bi = 0;     /* rows arrive in booking order, so one forward pass is enough */
        for (i = 0; i < n; i++) {
            Passenger *p;
            while (bi < nlist && strcmp(list[bi]->pnr, COL(r, i, 0)) != 0) {
                bi++;
            }
            if (bi >= nlist || list[bi]->npax >= MAX_PAX) {
                continue;
            }
            p = &list[bi]->pax[list[bi]->npax++];
            str_copy(p->name, sizeof(p->name), COL(r, i, 1));
            p->age = atoi(COL(r, i, 2));
            p->gender = COL(r, i, 3)[0];
            p->status = atoi(COL(r, i, 4));
            p->seat = atoi(COL(r, i, 5));
            p->bk_status = atoi(COL(r, i, 6));
            p->bk_no = atoi(COL(r, i, 7));
            p->refund = atoi(COL(r, i, 8));
        }
    }
    PQclear(r);
    for (i = 0; i < nlist; i++) {
        unsigned long v = strtoul(list[i]->pnr, NULL, 10);
        if (list[i]->npax == 0) {
            free(list[i]);
            continue;
        }
        if (v >= app->next_pnr) {
            app->next_pnr = v + 1;
        }
        rail_attach_loaded(app, list[i]);
    }
    free(list);
    rail_finish_load(app);

    /* Sessions */
    r = query("SELECT token,username,expires FROM railtkt_sessions");
    if (r == NULL) {
        return -1;
    }
    n = PQntuples(r);
    {
        int slot = 0;
        time_t now = time(NULL);
        for (i = 0; i < n && slot < MAX_SESSIONS; i++) {
            int u = auth_find_user(app, COL(r, i, 1));
            time_t exp = (time_t)strtol(COL(r, i, 2), NULL, 10) * 3600;
            if (u < 0 || exp <= now || strlen(COL(r, i, 0)) != 64) {
                continue;
            }
            str_copy(app->sessions[slot].token, sizeof(app->sessions[slot].token), COL(r, i, 0));
            app->sessions[slot].user = u;
            app->sessions[slot].expires = exp + 3599;
            slot++;
        }
    }
    PQclear(r);

    /* Everything now in memory is already stored: remember its fingerprints */
    sync(app, 0);
    return 0;
}

#endif /* USE_PG */
