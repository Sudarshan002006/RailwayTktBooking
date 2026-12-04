/*
 * db.h - Optional PostgreSQL storage (works with Supabase, Neon, Render ...).
 *
 * When the DATABASE_URL environment variable is set and the program was
 * compiled with -DUSE_PG (the Dockerfile does this), all data is kept in a
 * real database instead of the text files in data/.
 *
 *   railtkt_trains      one row per train
 *   railtkt_users       accounts (salted password hashes only)
 *   railtkt_sessions    logins
 *   railtkt_bookings    one row per PNR
 *   railtkt_passengers  one row per passenger, linked to its PNR
 *   railtkt_meta        counters such as the next PNR number
 */
#ifndef DB_H
#define DB_H

#include "model.h"

/* Connects and creates the tables if needed. Returns 1 if the database is in use. */
int db_open(void);

/* Reads everything into memory. Returns 0 on success. */
int db_load(App *app);

/* Writes only the rows that changed since the last save. Returns 0 on success. */
int db_save(App *app);

void db_close(void);

#endif /* DB_H */
