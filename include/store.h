/*
 * store.h - Plain-text persistence in the data/ folder.
 *
 *   data/trains.txt    T|number|name|from|to|dep|arr|km|days|active|SL:48:695|...
 *   data/users.txt     U|username|fullname|salt|hash|is_admin|created
 *   data/sessions.txt  S|token|username|expires
 *   data/bookings.txt  N|next_pnr
 *                      B|pnr|user|train|date|class|npax|fare_each|booked_at
 *                      P|name|age|gender|status|seat|bk_status|bk_no|refund
 */
#ifndef STORE_H
#define STORE_H

#include "model.h"

int store_load(App *app);      /* returns 0 on success */
int store_save(App *app);      /* returns 0 on success */

#endif /* STORE_H */
