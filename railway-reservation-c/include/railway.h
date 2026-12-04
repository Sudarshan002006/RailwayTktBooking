#ifndef RAILWAY_H
#define RAILWAY_H

#include <stddef.h>

/* Core train configuration and capacity limits */
#define TRAIN_NUMBER "12001"
#define TRAIN_NAME "Express 12001 (Central to Harbor)"
#define MAX_CONFIRMED_SEATS 10
#define MAX_WAITING_LIST 5

/* Fixed string buffer sizes (including null terminator) */
#define PNR_LEN 16
#define NAME_LEN 64

/* Ticket reservation status */
typedef enum {
    STATUS_CONFIRMED = 1,
    STATUS_WAITING = 2
} TicketStatus;

/* Return codes for booking operations */
typedef enum {
    BOOK_CONFIRMED = 0,
    BOOK_WAITING = 1,
    BOOK_FULL = 2,
    BOOK_INVALID_INPUT = 3,
    BOOK_MEMORY_ERROR = 4
} BookResult;

/* Return codes for cancellation operations */
typedef enum {
    CANCEL_CONFIRMED_OK = 0,
    CANCEL_WAITING_OK = 1,
    CANCEL_NOT_FOUND = 2,
    CANCEL_INVALID_PNR = 3
} CancelResult;

/* Ticket record stored in both the Linked List and the Waiting Queue */
typedef struct {
    char pnr[PNR_LEN];
    char name[NAME_LEN];
    int age;
    char gender;         /* 'M', 'F', or 'O' */
    int seat_or_pos;     /* 1..10 for confirmed seat, 1..5 for waiting position */
    TicketStatus status;
} Ticket;

/* Singly linked list node used by both confirmed list and waiting queue */
typedef struct TicketNode {
    Ticket ticket;
    struct TicketNode *next;
} TicketNode;

/* FIFO Queue implemented with a singly linked list for waiting passengers */
typedef struct {
    TicketNode *front;
    TicketNode *rear;
    int count;
} WaitingQueue;

/* Top-level reservation system state */
typedef struct {
    TicketNode *confirmed_head; /* Singly linked list sorted by seat number */
    int confirmed_count;
    WaitingQueue waiting;       /* FIFO queue for waiting list */
    int next_pnr_seq;           /* Starts at 1001 -> PNR1001, PNR1002, ... */
} ReservationSystem;

/* Lifecycle */
void railway_init(ReservationSystem *sys);
void railway_free(ReservationSystem *sys);

/* Validation & string helpers (pure C99, portable) */
int railway_validate_name(const char *raw_name, char *clean_out, size_t out_size);
int railway_validate_age(int age);
int railway_validate_gender(const char *raw_gender, char *gender_out);
int railway_normalize_pnr(const char *raw_pnr, char *pnr_out, size_t out_size);

/* Seat & status queries */
int railway_is_seat_occupied(const ReservationSystem *sys, int seat_no);
int railway_find_lowest_free_seat(const ReservationSystem *sys);
int railway_available_seats(const ReservationSystem *sys);
int railway_available_waiting_slots(const ReservationSystem *sys);
const Ticket *railway_find_by_seat(const ReservationSystem *sys, int seat_no);
const Ticket *railway_find_by_pnr(const ReservationSystem *sys, const char *raw_pnr);

/* Core operations */
BookResult railway_book_ticket(ReservationSystem *sys,
                               const char *raw_name,
                               int age,
                               const char *raw_gender,
                               Ticket *out_ticket,
                               char *err_msg,
                               size_t err_size);

CancelResult railway_cancel_ticket(ReservationSystem *sys,
                                   const char *raw_pnr,
                                   Ticket *out_cancelled,
                                   Ticket *out_promoted,
                                   int *was_promoted);

/* Internal insertion helpers used during file load */
int railway_insert_confirmed_node(ReservationSystem *sys, const Ticket *ticket);
int railway_enqueue_waiting_node(ReservationSystem *sys, const Ticket *ticket);
void railway_reindex_waiting(WaitingQueue *q);

#endif /* RAILWAY_H */
