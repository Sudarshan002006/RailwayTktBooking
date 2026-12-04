/*
 * rail.h - Train timetable, seat inventory, booking and cancellation logic.
 */
#ifndef RAIL_H
#define RAIL_H

#include "model.h"

void rail_init(App *app);
void rail_free(App *app);

/* Timetable */
Train *rail_find_train(App *app, const char *number);
int  train_class_index(const Train *t, const char *code);
int  train_runs_on(const Train *t, const char *date);
int  rail_add_train(App *app, const Train *t, char *err, size_t errn);
const char *class_label(const char *code);
int  class_is_known(const char *code);
void seat_label(const char *cls, int seat, char *out, size_t n);
int  journey_minutes(const Train *t);

/* Availability */
Inventory *rail_inventory(App *app, const char *train, const char *date,
                          const char *cls, int create);
int rail_free_seats(App *app, const Train *t, int ci, const char *date);
int rail_presold_count(const Train *t, int ci, const char *date);
int rail_seat_presold(const Train *t, int ci, const char *date, int seat);
int rail_wl_count(App *app, const Train *t, int ci, const char *date);

/* Validation */
int valid_person_name(const char *s);
int valid_gender(const char *s, char *out);
int rail_check_journey(App *app, const Train *t, const char *date,
                       char *err, size_t errn);

/* Booking & cancellation */
Booking *rail_find_booking(App *app, const char *pnr);
int  rail_book(App *app, const char *user, const Train *t, const char *date,
               const char *cls, const Passenger *in, int npax, int only_confirmed,
               Booking **out, char *err, size_t errn);
double booking_hours_left(App *app, const Booking *b);
int  rail_refund_for(App *app, const Booking *b, int pi);
int  rail_cancel(App *app, Booking *b, const int selected[MAX_PAX],
                 char *err, size_t errn);
int  booking_active_pax(const Booking *b);
int  booking_refund_total(const Booking *b);

/* Used while loading saved data */
void rail_attach_loaded(App *app, Booking *b);
void rail_finish_load(App *app);

#endif /* RAIL_H */
