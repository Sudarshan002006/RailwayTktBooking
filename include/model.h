/*
 * model.h - All data types of the RailTkt reservation system.
 *
 * Data structures used:
 *   - Array of Train records (timetable)
 *   - Singly linked list of Booking records (every PNR ever made)
 *   - Singly linked list of Inventory nodes, one per (train, date, class)
 *       * confirmed : singly linked list of SeatNode, kept sorted by seat
 *       * waiting   : FIFO queue (front/rear pointers) of SeatNode
 *   - Array of User records and a fixed table of login Sessions
 */
#ifndef MODEL_H
#define MODEL_H

#include <stddef.h>
#include <time.h>

#define APP_NAME            "RailTkt"
#define MAX_TRAINS          64
#define MAX_CLASSES         3
#define MAX_PAX             6
#define WL_LIMIT            10     /* waiting-list slots per train/date/class */
#define BOOKING_WINDOW_DAYS 92     /* booking opens three months ahead         */
#define MAX_USERS           1000
#define MAX_SESSIONS        128
#define SESSION_HOURS       8

/* One travel class of a train, e.g. SL with 48 berths at Rs 695 */
typedef struct {
    char code[4];
    int seats;
    int fare;
} ClassInfo;

/* One train in the timetable */
typedef struct {
    char number[8];
    char name[48];
    char from[32];
    char to[32];
    char dep[6];          /* "HH:MM" */
    char arr[6];          /* "HH:MM" (may be next day) */
    int distance;         /* km */
    char days[8];         /* "1111111" = Mon..Sun, '1' means it runs */
    int active;
    int ncls;
    ClassInfo cls[MAX_CLASSES];
} Train;

typedef enum {
    PAX_CNF = 1,          /* confirmed with a seat       */
    PAX_WL = 2,           /* on the waiting list         */
    PAX_CAN = 3           /* cancelled                   */
} PaxStatus;

typedef struct {
    char name[48];
    int age;
    char gender;          /* 'M', 'F' or 'O' */
    int status;           /* PaxStatus now                         */
    int seat;             /* seat number if CNF, WL position if WL */
    int bk_status;        /* status when the ticket was booked     */
    int bk_no;            /* seat / WL number when booked          */
    int refund;           /* amount refunded on cancellation       */
} Passenger;

/* One PNR (a ticket for 1..MAX_PAX passengers) */
typedef struct Booking {
    char pnr[12];
    char user[24];
    char train[8];
    char date[11];
    char cls[4];
    int npax;
    Passenger pax[MAX_PAX];
    int fare_each;
    long booked_at;
    struct Booking *next;
} Booking;

/* Node shared by the confirmed list and the waiting queue */
typedef struct SeatNode {
    Booking *bk;
    int pi;               /* passenger index inside bk->pax */
    struct SeatNode *next;
} SeatNode;

/* Seat inventory of one class of one train on one date */
typedef struct Inventory {
    char train[8];
    char date[11];
    char cls[4];
    SeatNode *confirmed;  /* sorted singly linked list */
    int ccount;
    SeatNode *wfront;     /* FIFO queue: dequeue here  */
    SeatNode *wrear;      /* FIFO queue: enqueue here  */
    int wcount;
    struct Inventory *next;
} Inventory;

typedef struct {
    char username[24];
    char fullname[48];
    char salt[17];
    char hash[65];
    int is_admin;
    long created;
} User;

typedef struct {
    char token[65];
    int user;             /* index into users[], -1 if slot free */
    time_t expires;
} Session;

/* Whole application state (kept in one static object) */
typedef struct {
    Train trains[MAX_TRAINS];
    int ntrains;

    Booking *bk_head;
    Booking *bk_tail;
    int nbookings;

    Inventory *inv;
    unsigned long next_pnr;

    User users[MAX_USERS];
    int nusers;
    Session sessions[MAX_SESSIONS];

    char data_dir[128];
} App;

#endif /* MODEL_H */
