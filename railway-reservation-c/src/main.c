#include <stdio.h>

#include "http_server.h"
#include "railway.h"
#include "storage.h"

int main(void) {
    ReservationSystem system_state;

    railway_init(&system_state);

    if (storage_load(&system_state, DATA_FILE_PATH) != 0) {
        fprintf(stderr, "Warning: could not fully load %s. Starting cleanly.\n", DATA_FILE_PATH);
    } else {
        printf("Loaded %s: %d confirmed, %d waiting (Next PNR: PNR%d)\n",
               DATA_FILE_PATH,
               system_state.confirmed_count,
               system_state.waiting.count,
               system_state.next_pnr_seq);
    }

    http_server_run(&system_state, DATA_FILE_PATH, SERVER_PORT);

    /* Persist final state and release every heap-allocated node before exit */
    storage_save(&system_state, DATA_FILE_PATH);
    railway_free(&system_state);
    printf("All memory freed and data saved to %s. Goodbye.\n", DATA_FILE_PATH);
    return 0;
}
