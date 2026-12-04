/*
 * RailTkt - Railway ticket booking website written entirely in C99.
 *
 * Usage:  railtkt [port]        (default port 8080)
 * Then open http://localhost:8080 in a browser.
 */
#include <stdio.h>
#include <stdlib.h>

#include "model.h"
#include "rail.h"
#include "server.h"
#include "store.h"
#include "util.h"

static App app;   /* large, so it lives in static storage rather than on the stack */

int main(int argc, char **argv) {
    int port = 8080;
    int rc;

    if (argc > 1 && !parse_int(argv[1], 1, 65535, &port)) {
        fprintf(stderr, "Usage: %s [port]\n", argv[0]);
        return 1;
    }

    rail_init(&app);
    str_copy(app.data_dir, sizeof(app.data_dir), "data");
    if (store_load(&app) != 0) {
        fprintf(stderr, "Warning: could not write to the data folder. Changes may not be saved.\n");
    }
    printf("Loaded %d trains, %d users, %d bookings from ./%s\n",
           app.ntrains, app.nusers, app.nbookings, app.data_dir);

    rc = server_run(&app, port);

    store_save(&app);
    rail_free(&app);
    printf("Data saved. Goodbye!\n");
    return rc == 0 ? 0 : 1;
}
