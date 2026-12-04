#include "railway.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Helper: safe bounded string copy guaranteed to null-terminate */
static void copy_string_safe(char *dst, size_t dst_size, const char *src) {
    size_t i = 0;
    if (dst == NULL || dst_size == 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    while (i + 1 < dst_size && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* Helper: case-insensitive string equality (pure C99) */
static int str_equals_ci(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

/* Initialize empty confirmed linked list, empty waiting queue, and PNR counter */
void railway_init(ReservationSystem *sys) {
    if (sys == NULL) {
        return;
    }
    sys->confirmed_head = NULL;
    sys->confirmed_count = 0;
    sys->waiting.front = NULL;
    sys->waiting.rear = NULL;
    sys->waiting.count = 0;
    sys->next_pnr_seq = 1001;
}

/* Free every heap-allocated node in both the confirmed list and waiting queue */
void railway_free(ReservationSystem *sys) {
    TicketNode *curr;
    TicketNode *next;

    if (sys == NULL) {
        return;
    }

    /* Free confirmed singly linked list */
    curr = sys->confirmed_head;
    while (curr != NULL) {
        next = curr->next;
        free(curr);
        curr = next;
    }
    sys->confirmed_head = NULL;
    sys->confirmed_count = 0;

    /* Free waiting FIFO linked-list queue */
    curr = sys->waiting.front;
    while (curr != NULL) {
        next = curr->next;
        free(curr);
        curr = next;
    }
    sys->waiting.front = NULL;
    sys->waiting.rear = NULL;
    sys->waiting.count = 0;
}

/* Validate passenger name: trim spaces, 1..60 printable chars, no '|' delimiter */
int railway_validate_name(const char *raw_name, char *clean_out, size_t out_size) {
    const char *start;
    const char *end;
    size_t len;
    size_t i;

    if (raw_name == NULL || clean_out == NULL || out_size < 2) {
        return 0;
    }

    start = raw_name;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }

    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1))) {
        end--;
    }

    len = (size_t)(end - start);
    if (len == 0 || len >= out_size || len > 60) {
        return 0;
    }

    for (i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)start[i];
        /* Allow printable ASCII only; disallow '|' to protect file storage */
        if (ch < 32 || ch > 126 || ch == '|') {
            return 0;
        }
        clean_out[i] = (char)ch;
    }
    clean_out[len] = '\0';
    return 1;
}

int railway_validate_age(int age) {
    return (age >= 1 && age <= 120);
}

int railway_validate_gender(const char *raw_gender, char *gender_out) {
    char trimmed[16];
    const char *start;
    const char *end;
    size_t len;

    if (raw_gender == NULL || gender_out == NULL) {
        return 0;
    }

    start = raw_gender;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1))) {
        end--;
    }

    len = (size_t)(end - start);
    if (len == 0 || len >= sizeof(trimmed)) {
        return 0;
    }
    memcpy(trimmed, start, len);
    trimmed[len] = '\0';

    if (str_equals_ci(trimmed, "M") || str_equals_ci(trimmed, "Male")) {
        *gender_out = 'M';
        return 1;
    }
    if (str_equals_ci(trimmed, "F") || str_equals_ci(trimmed, "Female")) {
        *gender_out = 'F';
        return 1;
    }
    if (str_equals_ci(trimmed, "O") || str_equals_ci(trimmed, "Other")) {
        *gender_out = 'O';
        return 1;
    }
    return 0;
}

/* Normalize PNR to uppercase (e.g., " pnr1001 " -> "PNR1001") and check format */
int railway_normalize_pnr(const char *raw_pnr, char *pnr_out, size_t out_size) {
    const char *start;
    const char *end;
    size_t len;
    size_t i;

    if (raw_pnr == NULL || pnr_out == NULL || out_size < 5) {
        return 0;
    }

    start = raw_pnr;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1))) {
        end--;
    }

    len = (size_t)(end - start);
    if (len < 4 || len >= out_size) {
        return 0;
    }

    for (i = 0; i < len; i++) {
        pnr_out[i] = (char)toupper((unsigned char)start[i]);
    }
    pnr_out[len] = '\0';

    /* Must start with "PNR" followed by 1 or more digits */
    if (strncmp(pnr_out, "PNR", 3) != 0) {
        return 0;
    }
    for (i = 3; i < len; i++) {
        if (!isdigit((unsigned char)pnr_out[i])) {
            return 0;
        }
    }
    return 1;
}

int railway_is_seat_occupied(const ReservationSystem *sys, int seat_no) {
    const TicketNode *curr;
    if (sys == NULL || seat_no < 1 || seat_no > MAX_CONFIRMED_SEATS) {
        return 0;
    }
    curr = sys->confirmed_head;
    while (curr != NULL) {
        if (curr->ticket.seat_or_pos == seat_no) {
            return 1;
        }
        curr = curr->next;
    }
    return 0;
}

/* Scan seats 1..10 and return the lowest seat number not in the confirmed list */
int railway_find_lowest_free_seat(const ReservationSystem *sys) {
    int seat;
    if (sys == NULL) {
        return 0;
    }
    for (seat = 1; seat <= MAX_CONFIRMED_SEATS; seat++) {
        if (!railway_is_seat_occupied(sys, seat)) {
            return seat;
        }
    }
    return 0; /* All 10 confirmed seats are occupied */
}

int railway_available_seats(const ReservationSystem *sys) {
    if (sys == NULL) {
        return 0;
    }
    return MAX_CONFIRMED_SEATS - sys->confirmed_count;
}

int railway_available_waiting_slots(const ReservationSystem *sys) {
    if (sys == NULL) {
        return 0;
    }
    return MAX_WAITING_LIST - sys->waiting.count;
}

const Ticket *railway_find_by_seat(const ReservationSystem *sys, int seat_no) {
    const TicketNode *curr;
    if (sys == NULL || seat_no < 1 || seat_no > MAX_CONFIRMED_SEATS) {
        return NULL;
    }
    curr = sys->confirmed_head;
    while (curr != NULL) {
        if (curr->ticket.seat_or_pos == seat_no) {
            return &curr->ticket;
        }
        curr = curr->next;
    }
    return NULL;
}

const Ticket *railway_find_by_pnr(const ReservationSystem *sys, const char *raw_pnr) {
    char pnr[PNR_LEN];
    const TicketNode *curr;

    if (sys == NULL || !railway_normalize_pnr(raw_pnr, pnr, sizeof(pnr))) {
        return NULL;
    }

    /* 1. Search confirmed singly linked list */
    curr = sys->confirmed_head;
    while (curr != NULL) {
        if (strcmp(curr->ticket.pnr, pnr) == 0) {
            return &curr->ticket;
        }
        curr = curr->next;
    }

    /* 2. Search waiting FIFO queue */
    curr = sys->waiting.front;
    while (curr != NULL) {
        if (strcmp(curr->ticket.pnr, pnr) == 0) {
            return &curr->ticket;
        }
        curr = curr->next;
    }

    return NULL;
}

/* Insert an existing heap node into the confirmed linked list sorted by seat_no */
static void insert_confirmed_sorted(ReservationSystem *sys, TicketNode *node) {
    TicketNode *curr;

    if (sys->confirmed_head == NULL ||
        node->ticket.seat_or_pos < sys->confirmed_head->ticket.seat_or_pos) {
        node->next = sys->confirmed_head;
        sys->confirmed_head = node;
    } else {
        curr = sys->confirmed_head;
        while (curr->next != NULL &&
               curr->next->ticket.seat_or_pos < node->ticket.seat_or_pos) {
            curr = curr->next;
        }
        node->next = curr->next;
        curr->next = node;
    }
    sys->confirmed_count++;
}

int railway_insert_confirmed_node(ReservationSystem *sys, const Ticket *ticket) {
    TicketNode *node;

    if (sys == NULL || ticket == NULL || sys->confirmed_count >= MAX_CONFIRMED_SEATS) {
        return -1;
    }

    node = (TicketNode *)malloc(sizeof(TicketNode));
    if (node == NULL) {
        return -1;
    }

    node->ticket = *ticket;
    node->ticket.status = STATUS_CONFIRMED;
    node->next = NULL;

    insert_confirmed_sorted(sys, node);
    return 0;
}

/* Enqueue a new waiting passenger at the rear of the FIFO queue */
int railway_enqueue_waiting_node(ReservationSystem *sys, const Ticket *ticket) {
    TicketNode *node;

    if (sys == NULL || ticket == NULL || sys->waiting.count >= MAX_WAITING_LIST) {
        return -1;
    }

    node = (TicketNode *)malloc(sizeof(TicketNode));
    if (node == NULL) {
        return -1;
    }

    node->ticket = *ticket;
    node->ticket.status = STATUS_WAITING;
    node->ticket.seat_or_pos = sys->waiting.count + 1;
    node->next = NULL;

    if (sys->waiting.rear == NULL) {
        /* Queue was empty: both front and rear point to the new node */
        sys->waiting.front = node;
        sys->waiting.rear = node;
    } else {
        /* Append after current rear and move rear pointer forward */
        sys->waiting.rear->next = node;
        sys->waiting.rear = node;
    }
    sys->waiting.count++;
    return 0;
}

/* Dequeue the first (oldest) passenger from the front of the FIFO queue */
static TicketNode *waiting_dequeue_front(WaitingQueue *q) {
    TicketNode *first;

    if (q == NULL || q->front == NULL) {
        return NULL;
    }

    first = q->front;
    q->front = first->next;
    if (q->front == NULL) {
        /* Queue became empty: reset rear pointer too */
        q->rear = NULL;
    }
    first->next = NULL;
    q->count--;
    return first;
}

/* Renumber waiting positions sequentially (1, 2, ..., count) after any removal */
void railway_reindex_waiting(WaitingQueue *q) {
    TicketNode *curr;
    int pos = 1;

    if (q == NULL) {
        return;
    }
    curr = q->front;
    while (curr != NULL) {
        curr->ticket.seat_or_pos = pos;
        pos++;
        curr = curr->next;
    }
}

BookResult railway_book_ticket(ReservationSystem *sys,
                               const char *raw_name,
                               int age,
                               const char *raw_gender,
                               Ticket *out_ticket,
                               char *err_msg,
                               size_t err_size) {
    char clean_name[NAME_LEN];
    char gender;
    int free_seat;
    Ticket ticket;

    if (err_msg != NULL && err_size > 0) {
        err_msg[0] = '\0';
    }
    if (sys == NULL) {
        copy_string_safe(err_msg, err_size, "Internal system error.");
        return BOOK_INVALID_INPUT;
    }

    /* Validate all fields before touching data structures */
    if (!railway_validate_name(raw_name, clean_name, sizeof(clean_name))) {
        copy_string_safe(
            err_msg,
            err_size,
            "Invalid name. Enter 1 to 60 printable characters without the '|' symbol."
        );
        return BOOK_INVALID_INPUT;
    }
    if (!railway_validate_age(age)) {
        copy_string_safe(err_msg, err_size, "Invalid age. Age must be between 1 and 120.");
        return BOOK_INVALID_INPUT;
    }
    if (!railway_validate_gender(raw_gender, &gender)) {
        copy_string_safe(err_msg, err_size, "Invalid gender. Choose Male (M), Female (F), or Other (O).");
        return BOOK_INVALID_INPUT;
    }

    /* Check seat availability first */
    free_seat = railway_find_lowest_free_seat(sys);
    if (free_seat == 0 && sys->waiting.count >= MAX_WAITING_LIST) {
        copy_string_safe(
            err_msg,
            err_size,
            "Booking rejected: all 10 confirmed seats and all 5 waiting list slots are full."
        );
        return BOOK_FULL;
    }

    /* Prepare ticket struct with unique sequential PNR */
    memset(&ticket, 0, sizeof(ticket));
    snprintf(ticket.pnr, sizeof(ticket.pnr), "PNR%d", sys->next_pnr_seq);
    copy_string_safe(ticket.name, sizeof(ticket.name), clean_name);
    ticket.age = age;
    ticket.gender = gender;

    if (free_seat > 0) {
        ticket.status = STATUS_CONFIRMED;
        ticket.seat_or_pos = free_seat;
        if (railway_insert_confirmed_node(sys, &ticket) != 0) {
            copy_string_safe(err_msg, err_size, "Memory allocation failed while booking seat.");
            return BOOK_MEMORY_ERROR;
        }
        sys->next_pnr_seq++;
        if (out_ticket != NULL) {
            *out_ticket = ticket;
        }
        return BOOK_CONFIRMED;
    }

    /* Confirmed seats are full -> enqueue into waiting list FIFO queue */
    ticket.status = STATUS_WAITING;
    ticket.seat_or_pos = sys->waiting.count + 1;
    if (railway_enqueue_waiting_node(sys, &ticket) != 0) {
        copy_string_safe(err_msg, err_size, "Memory allocation failed while adding to waiting list.");
        return BOOK_MEMORY_ERROR;
    }
    sys->next_pnr_seq++;
    if (out_ticket != NULL) {
        *out_ticket = ticket;
    }
    return BOOK_WAITING;
}

CancelResult railway_cancel_ticket(ReservationSystem *sys,
                                   const char *raw_pnr,
                                   Ticket *out_cancelled,
                                   Ticket *out_promoted,
                                   int *was_promoted) {
    char pnr[PNR_LEN];
    TicketNode *prev;
    TicketNode *curr;

    if (was_promoted != NULL) {
        *was_promoted = 0;
    }
    if (sys == NULL || !railway_normalize_pnr(raw_pnr, pnr, sizeof(pnr))) {
        return CANCEL_INVALID_PNR;
    }

    /* Case 1: Search the confirmed singly linked list */
    prev = NULL;
    curr = sys->confirmed_head;
    while (curr != NULL) {
        if (strcmp(curr->ticket.pnr, pnr) == 0) {
            int freed_seat = curr->ticket.seat_or_pos;
            TicketNode *promoted_node;

            if (out_cancelled != NULL) {
                *out_cancelled = curr->ticket;
            }

            /* Unlink and free the cancelled confirmed node */
            if (prev == NULL) {
                sys->confirmed_head = curr->next;
            } else {
                prev->next = curr->next;
            }
            free(curr);
            sys->confirmed_count--;

            /* Promote the FIRST waiting passenger (FIFO) into the freed seat */
            promoted_node = waiting_dequeue_front(&sys->waiting);
            if (promoted_node != NULL) {
                promoted_node->ticket.status = STATUS_CONFIRMED;
                promoted_node->ticket.seat_or_pos = freed_seat;
                insert_confirmed_sorted(sys, promoted_node);
                railway_reindex_waiting(&sys->waiting);

                if (out_promoted != NULL) {
                    *out_promoted = promoted_node->ticket;
                }
                if (was_promoted != NULL) {
                    *was_promoted = 1;
                }
            }
            return CANCEL_CONFIRMED_OK;
        }
        prev = curr;
        curr = curr->next;
    }

    /* Case 2: Search the waiting FIFO queue (supports cancelling from ANY position) */
    prev = NULL;
    curr = sys->waiting.front;
    while (curr != NULL) {
        if (strcmp(curr->ticket.pnr, pnr) == 0) {
            if (out_cancelled != NULL) {
                *out_cancelled = curr->ticket;
            }

            /* Unlink from front, middle, or rear safely */
            if (prev == NULL) {
                sys->waiting.front = curr->next;
            } else {
                prev->next = curr->next;
            }
            if (curr == sys->waiting.rear) {
                sys->waiting.rear = prev;
            }

            free(curr);
            sys->waiting.count--;
            railway_reindex_waiting(&sys->waiting);
            return CANCEL_WAITING_OK;
        }
        prev = curr;
        curr = curr->next;
    }

    return CANCEL_NOT_FOUND;
}
