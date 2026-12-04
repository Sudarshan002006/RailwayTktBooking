/*
 * auth.c - User accounts and login sessions.
 *
 * Passwords are never stored. We keep a random 16-character salt and
 * SHA-256(salt + password) re-hashed 5000 times.
 */
#include "auth.h"
#include "rail.h"
#include "sha256.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define HASH_ROUNDS 5000

/* Random hex string built from SHA-256 of several changing values */
void auth_random_hex(char *out, size_t nchars) {
    static unsigned long counter = 0;
    static int seeded = 0;
    size_t done = 0;

    if (!seeded) {
        srand((unsigned)time(NULL) ^ (unsigned)clock());
        seeded = 1;
    }
    while (done < nchars) {
        char seed[160];
        char hex[65];
        size_t take;
        int len = snprintf(seed, sizeof(seed), "%ld|%ld|%lu|%d|%d|%p",
                           (long)time(NULL), (long)clock(), ++counter,
                           rand(), rand(), (void *)&seed);
        sha256_hex(seed, (size_t)len, hex);
        take = nchars - done < 64 ? nchars - done : 64;
        memcpy(out + done, hex, take);
        done += take;
    }
    out[nchars] = '\0';
}

static void hash_password(const char *salt, const char *password, char out[65]) {
    char buf[256];
    int i;
    int len = snprintf(buf, sizeof(buf), "%s:%s", salt, password);
    if (len < 0 || (size_t)len >= sizeof(buf)) {
        len = (int)sizeof(buf) - 1;
    }
    sha256_hex(buf, (size_t)len, out);
    for (i = 0; i < HASH_ROUNDS; i++) {
        char round[100];
        int rl = snprintf(round, sizeof(round), "%s%s", out, salt);
        sha256_hex(round, (size_t)rl, out);
    }
}

int auth_find_user(App *app, const char *username) {
    int i;
    for (i = 0; i < app->nusers; i++) {
        if (str_ieq(app->users[i].username, username)) {
            return i;
        }
    }
    return -1;
}

int auth_password_ok(const char *password, char *err, size_t errn) {
    size_t n = strlen(password);
    int letters = 0;
    int digits = 0;
    const char *p;

    if (n < 6 || n > 64) {
        snprintf(err, errn, "Password must be 6 to 64 characters long.");
        return 0;
    }
    for (p = password; *p != '\0'; p++) {
        if (isalpha((unsigned char)*p)) letters++;
        if (isdigit((unsigned char)*p)) digits++;
    }
    if (letters == 0 || digits == 0) {
        snprintf(err, errn, "Password must contain at least one letter and one digit.");
        return 0;
    }
    return 1;
}

int auth_register(App *app, const char *username, const char *fullname,
                  const char *password, int is_admin, char *err, size_t errn) {
    User *u;
    size_t n = strlen(username);
    size_t i;

    if (app->nusers >= MAX_USERS) {
        snprintf(err, errn, "User limit reached.");
        return -1;
    }
    if (n < 3 || n > 20) {
        snprintf(err, errn, "Username must be 3 to 20 characters.");
        return -1;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)username[i];
        if (!(islower(c) || isdigit(c) || c == '_')) {
            snprintf(err, errn, "Username may use only lowercase letters, digits and '_'.");
            return -1;
        }
    }
    if (auth_find_user(app, username) >= 0) {
        snprintf(err, errn, "That username is already taken.");
        return -1;
    }
    if (!valid_person_name(fullname)) {
        snprintf(err, errn, "Enter your full name (letters and spaces, 2-40 characters).");
        return -1;
    }
    if (!auth_password_ok(password, err, errn)) {
        return -1;
    }

    u = &app->users[app->nusers];
    memset(u, 0, sizeof(*u));
    str_copy(u->username, sizeof(u->username), username);
    str_copy(u->fullname, sizeof(u->fullname), fullname);
    auth_random_hex(u->salt, 16);
    hash_password(u->salt, password, u->hash);
    u->is_admin = is_admin;
    u->created = (long)time(NULL);
    return app->nusers++;
}

int auth_verify(const App *app, int user, const char *password) {
    char h[65];
    int i;
    int diff = 0;
    if (user < 0 || user >= app->nusers) {
        return 0;
    }
    hash_password(app->users[user].salt, password, h);
    for (i = 0; i < 64; i++) {
        diff |= h[i] ^ app->users[user].hash[i];
    }
    return diff == 0;
}

int auth_login(App *app, const char *username, const char *password) {
    int u = auth_find_user(app, username);
    if (u < 0 || !auth_verify(app, u, password)) {
        return -1;
    }
    return u;
}

void auth_set_password(App *app, int user, const char *password) {
    User *u = &app->users[user];
    auth_random_hex(u->salt, 16);
    hash_password(u->salt, password, u->hash);
}

/* ------------------------------------------------------------------ */
/* Sessions                                                            */
/* ------------------------------------------------------------------ */

const char *auth_new_session(App *app, int user) {
    int i;
    int slot = 0;
    time_t now = time(NULL);
    time_t oldest = 0;

    for (i = 0; i < MAX_SESSIONS; i++) {
        Session *s = &app->sessions[i];
        if (s->user < 0 || s->expires < now) {
            slot = i;
            break;
        }
        if (i == 0 || s->expires < oldest) {   /* table full: reuse oldest */
            oldest = s->expires;
            slot = i;
        }
    }
    auth_random_hex(app->sessions[slot].token, 64);
    app->sessions[slot].user = user;
    app->sessions[slot].expires = now + SESSION_HOURS * 3600;
    return app->sessions[slot].token;
}

int auth_session_user(App *app, const char *token) {
    int i;
    time_t now = time(NULL);
    if (token == NULL || strlen(token) != 64) {
        return -1;
    }
    for (i = 0; i < MAX_SESSIONS; i++) {
        Session *s = &app->sessions[i];
        if (s->user >= 0 && strcmp(s->token, token) == 0) {
            if (s->expires < now) {
                s->user = -1;
                return -1;
            }
            s->expires = now + SESSION_HOURS * 3600;   /* sliding expiry */
            return s->user;
        }
    }
    return -1;
}

void auth_end_session(App *app, const char *token) {
    int i;
    for (i = 0; i < MAX_SESSIONS; i++) {
        if (app->sessions[i].user >= 0 && strcmp(app->sessions[i].token, token) == 0) {
            app->sessions[i].user = -1;
            app->sessions[i].token[0] = '\0';
        }
    }
}
