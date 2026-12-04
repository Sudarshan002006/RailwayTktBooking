/*
 * store.c - Load and save all data as human-readable pipe-delimited text.
 * Files are written to a temporary file first and then renamed, so a crash
 * while saving never leaves a half-written data file behind.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L   /* socket, select and mkdir on Linux with -std=c99 */
#endif

#include "store.h"
#include "auth.h"
#include "rail.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#define MAKE_DIR(p) mkdir(p, 0755)
#endif

static void path_of(const App *app, const char *file, char *out, size_t n) {
    snprintf(out, n, "%s/%s", app->data_dir, file);
}

static void strip_eol(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

/* Split "a|b|c" in place; returns number of fields */
static int split(char *line, char **f, int max) {
    int n = 0;
    char *p = line;
    f[n++] = p;
    while (*p != '\0' && n < max) {
        if (*p == '|') {
            *p = '\0';
            f[n++] = p + 1;
        }
        p++;
    }
    return n;
}

static FILE *open_tmp(const App *app, const char *file, char *tmp, size_t n) {
    char path[256];
    path_of(app, file, path, sizeof(path));
    snprintf(tmp, n, "%s.tmp", path);
    return fopen(tmp, "w");
}

static int commit_tmp(const App *app, const char *file, const char *tmp, FILE *fp) {
    char path[256];
    int bad = (fflush(fp) != 0) || ferror(fp);
    fclose(fp);
    if (bad) {
        remove(tmp);
        return -1;
    }
    path_of(app, file, path, sizeof(path));
#ifdef _WIN32
    remove(path);       /* rename() on Windows fails if the target exists */
#endif
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Seed data used on the very first run                                */
/* ------------------------------------------------------------------ */

static void seed_train(App *app, const char *no, const char *name, const char *from,
                       const char *to, const char *dep, const char *arr, int km,
                       const char *days, const char *c1, int s1, int f1,
                       const char *c2, int s2, int f2, const char *c3, int s3, int f3) {
    Train t;
    char err[160];

    memset(&t, 0, sizeof(t));
    str_copy(t.number, sizeof(t.number), no);
    str_copy(t.name, sizeof(t.name), name);
    str_copy(t.from, sizeof(t.from), from);
    str_copy(t.to, sizeof(t.to), to);
    str_copy(t.dep, sizeof(t.dep), dep);
    str_copy(t.arr, sizeof(t.arr), arr);
    str_copy(t.days, sizeof(t.days), days);
    t.distance = km;
    t.active = 1;
    if (c1) { str_copy(t.cls[t.ncls].code, 4, c1); t.cls[t.ncls].seats = s1; t.cls[t.ncls].fare = f1; t.ncls++; }
    if (c2) { str_copy(t.cls[t.ncls].code, 4, c2); t.cls[t.ncls].seats = s2; t.cls[t.ncls].fare = f2; t.ncls++; }
    if (c3) { str_copy(t.cls[t.ncls].code, 4, c3); t.cls[t.ncls].seats = s3; t.cls[t.ncls].fare = f3; t.ncls++; }
    if (rail_add_train(app, &t, err, sizeof(err)) != 0) {
        fprintf(stderr, "Seed train %s rejected: %s\n", no, err);
    }
}

static void seed_trains(App *app) {
    seed_train(app, "12951", "Western Superfast", "New Delhi", "Mumbai Central", "16:35", "08:35", 1386, "1111111",
               "SL", 72, 735, "3A", 64, 1905, "2A", 48, 2715);
    seed_train(app, "12952", "Western Superfast", "Mumbai Central", "New Delhi", "17:00", "08:32", 1386, "1111111",
               "SL", 72, 735, "3A", 64, 1905, "2A", 48, 2715);
    seed_train(app, "12627", "Deccan Superfast", "Bengaluru", "New Delhi", "19:20", "09:00", 2365, "1111111",
               "SL", 72, 945, "3A", 64, 2470, "2A", 48, 3620);
    seed_train(app, "12628", "Deccan Superfast", "New Delhi", "Bengaluru", "20:15", "13:40", 2365, "1111111",
               "SL", 72, 945, "3A", 64, 2470, "2A", 48, 3620);
    seed_train(app, "12301", "Eastern Express", "Howrah", "New Delhi", "16:50", "10:00", 1447, "1111111",
               "3A", 64, 2785, "2A", 48, 3805, "1A", 24, 4760);
    seed_train(app, "12302", "Eastern Express", "New Delhi", "Howrah", "16:55", "09:55", 1447, "1111111",
               "3A", 64, 2785, "2A", 48, 3805, "1A", 24, 4760);
    seed_train(app, "12007", "Garden City Intercity", "Chennai Central", "Bengaluru", "06:00", "11:00", 359, "1111110",
               "CC", 78, 795, "2S", 108, 205, NULL, 0, 0);
    seed_train(app, "12008", "Garden City Intercity", "Bengaluru", "Chennai Central", "16:25", "21:25", 359, "1111110",
               "CC", 78, 795, "2S", 108, 205, NULL, 0, 0);
    seed_train(app, "12015", "Pink City Intercity", "New Delhi", "Jaipur", "06:05", "10:40", 303, "1111111",
               "CC", 78, 760, "2S", 108, 180, NULL, 0, 0);
    seed_train(app, "12016", "Pink City Intercity", "Jaipur", "New Delhi", "17:45", "22:30", 303, "1111111",
               "CC", 78, 760, "2S", 108, 180, NULL, 0, 0);
    seed_train(app, "12133", "Konkan Coast Express", "Mumbai Central", "Bengaluru", "21:30", "20:15", 1210, "1010100",
               "SL", 72, 680, "3A", 64, 1790, NULL, 0, 0);
    seed_train(app, "12134", "Konkan Coast Express", "Bengaluru", "Mumbai Central", "20:00", "18:40", 1210, "0101010",
               "SL", 72, 680, "3A", 64, 1790, NULL, 0, 0);
    /* Very small train so the waiting list can be demonstrated quickly */
    seed_train(app, "10001", "Taj Demo Express", "New Delhi", "Agra", "07:10", "09:20", 233, "1111111",
               "SL", 4, 185, "3A", 2, 520, NULL, 0, 0);
    seed_train(app, "10002", "Taj Demo Express", "Agra", "New Delhi", "18:30", "20:45", 233, "1111111",
               "SL", 4, 185, "3A", 2, 520, NULL, 0, 0);
}

/* ------------------------------------------------------------------ */
/* Load                                                                */
/* ------------------------------------------------------------------ */

static int load_trains(App *app) {
    char path[256];
    char line[512];
    FILE *fp;

    path_of(app, "trains.txt", path, sizeof(path));
    fp = fopen(path, "r");
    if (fp == NULL) {
        return 1;   /* first run */
    }
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *f[16];
        int n;
        int i;
        Train t;
        char err[160];

        strip_eol(line);
        if (line[0] != 'T') {
            continue;
        }
        n = split(line, f, 16);
        if (n < 11) {
            continue;
        }
        memset(&t, 0, sizeof(t));
        str_copy(t.number, sizeof(t.number), f[1]);
        str_copy(t.name, sizeof(t.name), f[2]);
        str_copy(t.from, sizeof(t.from), f[3]);
        str_copy(t.to, sizeof(t.to), f[4]);
        str_copy(t.dep, sizeof(t.dep), f[5]);
        str_copy(t.arr, sizeof(t.arr), f[6]);
        parse_int(f[7], 0, 100000, &t.distance);
        str_copy(t.days, sizeof(t.days), f[8]);
        parse_int(f[9], 0, 1, &t.active);
        for (i = 10; i < n && t.ncls < MAX_CLASSES; i++) {
            ClassInfo *c = &t.cls[t.ncls];
            char code[8];
            if (sscanf(f[i], "%3[^:]:%d:%d", code, &c->seats, &c->fare) == 3) {
                str_copy(c->code, sizeof(c->code), code);
                t.ncls++;
            }
        }
        {
            int active = t.active;
            t.active = 1;
            if (rail_add_train(app, &t, err, sizeof(err)) == 0) {
                app->trains[app->ntrains - 1].active = active;
            } else {
                fprintf(stderr, "Skipping train %s in trains.txt: %s\n", t.number, err);
            }
        }
    }
    fclose(fp);
    return 0;
}

static int load_users(App *app) {
    char path[256];
    char line[512];
    FILE *fp;

    path_of(app, "users.txt", path, sizeof(path));
    fp = fopen(path, "r");
    if (fp == NULL) {
        return 1;
    }
    while (fgets(line, sizeof(line), fp) != NULL && app->nusers < MAX_USERS) {
        char *f[8];
        User *u = &app->users[app->nusers];
        int admin = 0;

        strip_eol(line);
        if (line[0] != 'U' || split(line, f, 8) != 7) {
            continue;
        }
        if (strlen(f[4]) != 64 || auth_find_user(app, f[1]) >= 0) {
            continue;
        }
        memset(u, 0, sizeof(*u));
        str_copy(u->username, sizeof(u->username), f[1]);
        str_copy(u->fullname, sizeof(u->fullname), f[2]);
        str_copy(u->salt, sizeof(u->salt), f[3]);
        str_copy(u->hash, sizeof(u->hash), f[4]);
        parse_int(f[5], 0, 1, &admin);
        u->is_admin = admin;
        u->created = strtol(f[6], NULL, 10);
        app->nusers++;
    }
    fclose(fp);
    return 0;
}

static int load_bookings(App *app) {
    char path[256];
    char line[512];
    FILE *fp;
    Booking *cur = NULL;
    int expect = 0;

    path_of(app, "bookings.txt", path, sizeof(path));
    fp = fopen(path, "r");
    if (fp == NULL) {
        return 1;
    }
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *f[12];
        int n;

        strip_eol(line);
        n = split(line, f, 12);
        if (strcmp(f[0], "N") == 0 && n == 2) {
            unsigned long v = strtoul(f[1], NULL, 10);
            if (v > app->next_pnr) {
                app->next_pnr = v;
            }
        } else if (strcmp(f[0], "B") == 0 && n == 9) {
            if (cur != NULL) {                   /* previous booking incomplete */
                free(cur);
            }
            cur = (Booking *)calloc(1, sizeof(Booking));
            if (cur == NULL) {
                break;
            }
            str_copy(cur->pnr, sizeof(cur->pnr), f[1]);
            str_copy(cur->user, sizeof(cur->user), f[2]);
            str_copy(cur->train, sizeof(cur->train), f[3]);
            str_copy(cur->date, sizeof(cur->date), f[4]);
            str_copy(cur->cls, sizeof(cur->cls), f[5]);
            if (!parse_int(f[6], 1, MAX_PAX, &expect) || rail_find_booking(app, cur->pnr) != NULL) {
                free(cur);
                cur = NULL;
                continue;
            }
            parse_int(f[7], 0, 1000000, &cur->fare_each);
            cur->booked_at = strtol(f[8], NULL, 10);
        } else if (strcmp(f[0], "P") == 0 && n == 9 && cur != NULL) {
            Passenger *p = &cur->pax[cur->npax];
            str_copy(p->name, sizeof(p->name), f[1]);
            parse_int(f[2], 0, 150, &p->age);
            p->gender = f[3][0];
            parse_int(f[4], 1, 3, &p->status);
            parse_int(f[5], 0, 100000, &p->seat);
            parse_int(f[6], 1, 3, &p->bk_status);
            parse_int(f[7], 0, 100000, &p->bk_no);
            parse_int(f[8], 0, 1000000, &p->refund);
            cur->npax++;
            if (cur->npax == expect) {
                unsigned long v = strtoul(cur->pnr, NULL, 10);
                if (v >= app->next_pnr) {
                    app->next_pnr = v + 1;
                }
                rail_attach_loaded(app, cur);
                cur = NULL;
            }
        }
    }
    free(cur);
    fclose(fp);
    rail_finish_load(app);
    return 0;
}

/* Logged-in sessions survive a restart, so nobody is logged out mid-booking */
static void load_sessions(App *app) {
    char path[256];
    char line[256];
    FILE *fp;
    int slot = 0;
    time_t now = time(NULL);

    path_of(app, "sessions.txt", path, sizeof(path));
    fp = fopen(path, "r");
    if (fp == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), fp) != NULL && slot < MAX_SESSIONS) {
        char *f[5];
        int u;
        long exp;
        strip_eol(line);
        if (line[0] != 'S' || split(line, f, 5) != 4 || strlen(f[1]) != 64) {
            continue;
        }
        u = auth_find_user(app, f[2]);
        exp = strtol(f[3], NULL, 10);
        if (u < 0 || exp <= (long)now) {
            continue;
        }
        str_copy(app->sessions[slot].token, sizeof(app->sessions[slot].token), f[1]);
        app->sessions[slot].user = u;
        app->sessions[slot].expires = (time_t)exp;
        slot++;
    }
    fclose(fp);
}

int store_load(App *app) {
    int fresh_trains;
    int fresh_users;

    MAKE_DIR(app->data_dir);
    fresh_trains = load_trains(app);
    fresh_users = load_users(app);
    load_bookings(app);
    load_sessions(app);

    if (fresh_trains == 1 && app->ntrains == 0) {
        seed_trains(app);
        printf("First run: created the starter timetable (%d trains).\n", app->ntrains);
    }
    if (fresh_users == 1 && app->nusers == 0) {
        char err[160];
        const char *pw = getenv("ADMIN_PASSWORD");
        int custom = pw != NULL && auth_password_ok(pw, err, sizeof(err));
        if (!custom) {
            pw = "admin123";
        }
        if (auth_register(app, "admin", "Station Master", pw, 1, err, sizeof(err)) >= 0) {
            printf("First run: admin account created  ->  username: admin   password: %s\n",
                   custom ? "(from ADMIN_PASSWORD)" : "admin123");
            printf("           Log in and change this password from the Account page.\n");
        }
    }
    return store_save(app);
}

/* ------------------------------------------------------------------ */
/* Save                                                                */
/* ------------------------------------------------------------------ */

int store_save(App *app) {
    char tmp[300];
    FILE *fp;
    int i;
    int j;
    int rc = 0;
    Booking *b;

    fp = open_tmp(app, "trains.txt", tmp, sizeof(tmp));
    if (fp == NULL) {
        return -1;
    }
    fprintf(fp, "# T|number|name|from|to|dep|arr|km|days(Mon..Sun)|active|class:seats:fare...\n");
    for (i = 0; i < app->ntrains; i++) {
        Train *t = &app->trains[i];
        fprintf(fp, "T|%s|%s|%s|%s|%s|%s|%d|%s|%d", t->number, t->name, t->from, t->to,
                t->dep, t->arr, t->distance, t->days, t->active);
        for (j = 0; j < t->ncls; j++) {
            fprintf(fp, "|%s:%d:%d", t->cls[j].code, t->cls[j].seats, t->cls[j].fare);
        }
        fputc('\n', fp);
    }
    rc |= commit_tmp(app, "trains.txt", tmp, fp);

    fp = open_tmp(app, "users.txt", tmp, sizeof(tmp));
    if (fp == NULL) {
        return -1;
    }
    fprintf(fp, "# U|username|fullname|salt|sha256|is_admin|created\n");
    for (i = 0; i < app->nusers; i++) {
        User *u = &app->users[i];
        fprintf(fp, "U|%s|%s|%s|%s|%d|%ld\n", u->username, u->fullname, u->salt, u->hash,
                u->is_admin, u->created);
    }
    rc |= commit_tmp(app, "users.txt", tmp, fp);

    fp = open_tmp(app, "bookings.txt", tmp, sizeof(tmp));
    if (fp == NULL) {
        return -1;
    }
    fprintf(fp, "# B|pnr|user|train|date|class|npax|fare_each|booked_at\n");
    fprintf(fp, "# P|name|age|gender|status(1=CNF,2=WL,3=CAN)|seat_or_wl|booked_status|booked_no|refund\n");
    fprintf(fp, "N|%lu\n", app->next_pnr);
    for (b = app->bk_head; b != NULL; b = b->next) {
        fprintf(fp, "B|%s|%s|%s|%s|%s|%d|%d|%ld\n", b->pnr, b->user, b->train, b->date,
                b->cls, b->npax, b->fare_each, b->booked_at);
        for (j = 0; j < b->npax; j++) {
            Passenger *p = &b->pax[j];
            fprintf(fp, "P|%s|%d|%c|%d|%d|%d|%d|%d\n", p->name, p->age, p->gender, p->status,
                    p->seat, p->bk_status, p->bk_no, p->refund);
        }
    }
    rc |= commit_tmp(app, "bookings.txt", tmp, fp);

    fp = open_tmp(app, "sessions.txt", tmp, sizeof(tmp));
    if (fp == NULL) {
        return -1;
    }
    fprintf(fp, "# S|token|username|expires (logins that survive a restart)\n");
    for (i = 0; i < MAX_SESSIONS; i++) {
        const Session *s = &app->sessions[i];
        if (s->user >= 0 && s->user < app->nusers && s->expires > time(NULL)) {
            fprintf(fp, "S|%s|%s|%ld\n", s->token, app->users[s->user].username, (long)s->expires);
        }
    }
    rc |= commit_tmp(app, "sessions.txt", tmp, fp);
    return rc ? -1 : 0;
}
