#ifndef STORAGE_H
#define STORAGE_H

#include "railway.h"

/* Default plain-text file used to persist tickets across server restarts */
#define DATA_FILE_PATH "tickets.txt"

/*
 * Loads saved tickets and next PNR sequence from a pipe-delimited plain-text file.
 * If the file does not exist yet, leaves the system cleanly initialized and returns 0.
 * Returns 0 on success, -1 on I/O or memory error.
 */
int storage_load(ReservationSystem *sys, const char *filepath);

/*
 * Saves next PNR sequence, all confirmed tickets, and all waiting tickets
 * to a readable pipe-delimited plain-text file.
 * Returns 0 on success, -1 on I/O error.
 */
int storage_save(const ReservationSystem *sys, const char *filepath);

#endif /* STORAGE_H */
