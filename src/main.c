/*
 * RailTkt - Railway ticket booking website written entirely in C99.
 *
 * Usage:  railtkt [port]        (default port 8080, this computer only)
 *
 * Environment variables (used by cloud hosts such as Render or Railway):
 *   PORT            listen on this port on ALL interfaces
 *   DATA_DIR        folder for the data files            (default: data)
 *   ADMIN_PASSWORD  password for the first-run admin     (default: admin123)
 *   DATABASE_URL    PostgreSQL connection string; when set, data is kept in
 *                   the database instead of text files (needs a -DUSE_PG build)
 * The same settings can be put in a .env file next to the program.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L   /* setenv */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"
#include "model.h"
#include "rail.h"
#include "server.h"
#include "store.h"
#include "util.h"

/*
 * Reads KEY=VALUE lines from a .env file in the current folder (if there is
 * one) into the environment. Real environment variables win over the file.
 */
static void load_dotenv(void) {
    char line[1024];
    FILE *fp = fopen(".env", "r");
    if (fp == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *eq;
        char *val;
        size_t n;
        str_trim(line);
        if (line[0] == '#' || line[0] == '\0' || (eq = strchr(line, '=')) == NULL) {
            continue;
        }
        *eq = '\0';
        val = eq + 1;
        str_trim(line);
        str_trim(val);
        n = strlen(val);
        if (n >= 2 && (val[0] == '"' || val[0] == '\'') && val[n - 1] == val[0]) {
            val[n - 1] = '\0';
            val++;
        }
        if (line[0] == '\0' || getenv(line) != NULL) {
            continue;
        }
#ifdef _WIN32
        _putenv_s(line, val);
#else
        setenv(line, val, 0);
#endif
    }
    fclose(fp);
}

static App app;   /* large, so it lives in static storage rather than on the stack */

int main(int argc, char **argv) {
    int port = 8080;
    int public_bind = 0;
    int rc;
    const char *env_port;
    const char *env_dir;

    load_dotenv();
    env_port = getenv("PORT");
    env_dir = getenv("DATA_DIR");
    setvbuf(stdout, NULL, _IOLBF, 0);   /* show log lines immediately in cloud logs */

    if (env_port != NULL && parse_int(env_port, 1, 65535, &port)) {
        public_bind = 1;
    }
    if (argc > 1 && !parse_int(argv[1], 1, 65535, &port)) {
        fprintf(stderr, "Usage: %s [port]\n", argv[0]);
        return 1;
    }

    rail_init(&app);
    str_copy(app.data_dir, sizeof(app.data_dir),
             (env_dir != NULL && env_dir[0] != '\0') ? env_dir : "data");
    if (store_load(&app) != 0) {
        fprintf(stderr, "Warning: could not write to the data folder. Changes may not be saved.\n");
    }
    printf("Loaded %d trains, %d users, %d bookings from %s/\n",
           app.ntrains, app.nusers, app.nbookings, app.data_dir);

    rc = server_run(&app, port, public_bind);

    store_save(&app);
    db_close();
    rail_free(&app);
    printf("Data saved. Goodbye!\n");
    return rc == 0 ? 0 : 1;
}
