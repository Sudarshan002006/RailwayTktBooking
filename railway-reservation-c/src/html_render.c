#include "html_render.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Ensure buffer has room for at least extra_len bytes plus null terminator */
static int html_buf_reserve(HtmlBuf *buf, size_t extra_len) {
    size_t needed;
    size_t new_cap;
    char *new_data;

    if (buf == NULL || buf->error) {
        return -1;
    }
    if (extra_len > ((size_t)-1) - buf->len - 1) {
        buf->error = 1;
        return -1;
    }

    needed = buf->len + extra_len + 1;
    if (needed <= buf->cap) {
        return 0;
    }

    new_cap = (buf->cap == 0) ? 1024 : buf->cap;
    while (new_cap < needed) {
        if (new_cap > ((size_t)-1) / 2) {
            new_cap = needed;
            break;
        }
        new_cap *= 2;
    }

    new_data = (char *)realloc(buf->data, new_cap);
    if (new_data == NULL) {
        buf->error = 1;
        return -1;
    }
    buf->data = new_data;
    buf->cap = new_cap;
    return 0;
}

int html_buf_init(HtmlBuf *buf, size_t initial_cap) {
    if (buf == NULL) {
        return -1;
    }
    if (initial_cap < 256) {
        initial_cap = 256;
    }
    buf->data = (char *)malloc(initial_cap);
    if (buf->data == NULL) {
        buf->len = 0;
        buf->cap = 0;
        buf->error = 1;
        return -1;
    }
    buf->data[0] = '\0';
    buf->len = 0;
    buf->cap = initial_cap;
    buf->error = 0;
    return 0;
}

void html_buf_free(HtmlBuf *buf) {
    if (buf == NULL) {
        return;
    }
    free(buf->data);
    buf->data = NULL;
    buf->len = 0;
    buf->cap = 0;
    buf->error = 0;
}

int html_buf_append_str(HtmlBuf *buf, const char *str) {
    size_t slen;
    if (buf == NULL || str == NULL) {
        return -1;
    }
    slen = strlen(str);
    if (html_buf_reserve(buf, slen) != 0) {
        return -1;
    }
    memcpy(buf->data + buf->len, str, slen + 1);
    buf->len += slen;
    return 0;
}

int html_buf_append_fmt(HtmlBuf *buf, const char *fmt, ...) {
    va_list args;
    va_list args_copy;
    int needed;

    if (buf == NULL || fmt == NULL || buf->error) {
        return -1;
    }

    va_start(args, fmt);
    va_copy(args_copy, args);
    needed = vsnprintf(NULL, 0, fmt, args_copy);
    va_end(args_copy);

    if (needed < 0) {
        va_end(args);
        buf->error = 1;
        return -1;
    }

    if (html_buf_reserve(buf, (size_t)needed) != 0) {
        va_end(args);
        return -1;
    }

    vsnprintf(buf->data + buf->len, (size_t)needed + 1, fmt, args);
    buf->len += (size_t)needed;
    va_end(args);
    return 0;
}

/* Escape HTML special characters to prevent markup injection (XSS) */
int html_buf_append_escaped(HtmlBuf *buf, const char *raw_text) {
    const char *p;
    if (buf == NULL || raw_text == NULL) {
        return -1;
    }
    for (p = raw_text; *p != '\0'; p++) {
        switch (*p) {
            case '&':
                if (html_buf_append_str(buf, "&amp;") != 0) return -1;
                break;
            case '<':
                if (html_buf_append_str(buf, "&lt;") != 0) return -1;
                break;
            case '>':
                if (html_buf_append_str(buf, "&gt;") != 0) return -1;
                break;
            case '"':
                if (html_buf_append_str(buf, "&quot;") != 0) return -1;
                break;
            case '\'':
                if (html_buf_append_str(buf, "&#39;") != 0) return -1;
                break;
            default: {
                char single[2];
                single[0] = *p;
                single[1] = '\0';
                if (html_buf_append_str(buf, single) != 0) return -1;
                break;
            }
        }
    }
    return 0;
}

static const char *gender_label(char g) {
    if (g == 'M') return "Male";
    if (g == 'F') return "Female";
    return "Other";
}

/* Shared basic HTML header and navigation links (no CSS, no JS) */
static int append_page_header(HtmlBuf *buf, const char *page_title) {
    if (html_buf_append_str(buf, "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n") != 0) return -1;
    if (html_buf_append_str(buf, "<meta charset=\"UTF-8\">\n<title>") != 0) return -1;
    if (html_buf_append_escaped(buf, page_title) != 0) return -1;
    if (html_buf_append_str(buf, " - " TRAIN_NAME "</title>\n</head>\n<body>\n") != 0) return -1;

    if (html_buf_append_str(buf, "<h1>" TRAIN_NAME " - Railway Reservation</h1>\n") != 0) return -1;
    if (html_buf_append_str(buf,
        "<p><strong>Navigation:</strong> "
        "<a href=\"/\">Home</a> | "
        "<a href=\"/book\">Book Ticket</a> | "
        "<a href=\"/cancel\">Cancel Ticket</a> | "
        "<a href=\"/search\">Search PNR</a> | "
        "<a href=\"/confirmed\">Confirmed List</a> | "
        "<a href=\"/waiting\">Waiting List</a></p>\n"
        "<hr>\n") != 0) {
        return -1;
    }
    return 0;
}

static int append_page_footer(HtmlBuf *buf) {
    return html_buf_append_str(
        buf,
        "<hr>\n"
        "<p><small>Pure C99 Socket HTTP Server | Confirmed Linked List (10 seats) "
        "&amp; Waiting FIFO Queue (5 slots)</small></p>\n"
        "</body>\n</html>\n"
    );
}

static int append_ticket_table(HtmlBuf *buf, const Ticket *t) {
    if (html_buf_append_str(buf, "<table border=\"1\" cellpadding=\"6\" cellspacing=\"0\">\n") != 0) {
        return -1;
    }
    if (html_buf_append_str(buf, "<tr><th>PNR</th><td><strong>") != 0) return -1;
    if (html_buf_append_escaped(buf, t->pnr) != 0) return -1;
    if (html_buf_append_str(buf, "</strong></td></tr>\n") != 0) return -1;

    if (html_buf_append_str(buf, "<tr><th>Passenger Name</th><td>") != 0) return -1;
    if (html_buf_append_escaped(buf, t->name) != 0) return -1;
    if (html_buf_append_str(buf, "</td></tr>\n") != 0) return -1;

    if (html_buf_append_fmt(buf, "<tr><th>Age</th><td>%d</td></tr>\n", t->age) != 0) return -1;
    if (html_buf_append_fmt(buf, "<tr><th>Gender</th><td>%s (%c)</td></tr>\n",
                            gender_label(t->gender), t->gender) != 0) return -1;

    if (t->status == STATUS_CONFIRMED) {
        if (html_buf_append_str(buf, "<tr><th>Status</th><td>CONFIRMED</td></tr>\n") != 0) return -1;
        if (html_buf_append_fmt(buf, "<tr><th>Seat Number</th><td>Seat %d</td></tr>\n",
                                t->seat_or_pos) != 0) return -1;
    } else {
        if (html_buf_append_str(buf, "<tr><th>Status</th><td>WAITING</td></tr>\n") != 0) return -1;
        if (html_buf_append_fmt(buf, "<tr><th>Waiting Position</th><td>WL-%d</td></tr>\n",
                                t->seat_or_pos) != 0) return -1;
    }

    return html_buf_append_str(buf, "</table>\n");
}

/* Page 1: Home with live seat availability */
int html_render_home(HtmlBuf *buf, const ReservationSystem *sys) {
    int seat;
    int free_seats = railway_available_seats(sys);
    int free_wl = railway_available_waiting_slots(sys);
    int lowest_free = railway_find_lowest_free_seat(sys);

    if (append_page_header(buf, "Home") != 0) return -1;

    if (html_buf_append_str(buf, "<h2>Train Seat Availability Summary</h2>\n") != 0) return -1;
    if (html_buf_append_fmt(buf,
        "<table border=\"1\" cellpadding=\"6\" cellspacing=\"0\">\n"
        "<tr><th>Train</th><td>%s</td></tr>\n"
        "<tr><th>Confirmed Seats Booked</th><td>%d / %d</td></tr>\n"
        "<tr><th>Confirmed Seats Available</th><td><strong>%d</strong></td></tr>\n"
        "<tr><th>Waiting List Occupied</th><td>%d / %d</td></tr>\n"
        "<tr><th>Waiting Slots Available</th><td><strong>%d</strong></td></tr>\n",
        TRAIN_NAME,
        sys->confirmed_count, MAX_CONFIRMED_SEATS,
        free_seats,
        sys->waiting.count, MAX_WAITING_LIST,
        free_wl) != 0) {
        return -1;
    }

    if (lowest_free > 0) {
        if (html_buf_append_fmt(buf,
            "<tr><th>Next Booking Assignment</th><td>Seat %d (Confirmed)</td></tr>\n",
            lowest_free) != 0) return -1;
    } else if (free_wl > 0) {
        if (html_buf_append_fmt(buf,
            "<tr><th>Next Booking Assignment</th><td>WL-%d (Waiting Queue)</td></tr>\n",
            sys->waiting.count + 1) != 0) return -1;
    } else {
        if (html_buf_append_str(buf,
            "<tr><th>Next Booking Assignment</th><td>FULL (Booking Closed)</td></tr>\n") != 0) {
            return -1;
        }
    }
    if (html_buf_append_str(buf, "</table>\n") != 0) return -1;

    if (html_buf_append_str(buf, "<h3>Seat Map (Seats 1 to 10)</h3>\n") != 0) return -1;
    if (html_buf_append_str(buf,
        "<table border=\"1\" cellpadding=\"6\" cellspacing=\"0\">\n"
        "<tr><th>Seat No.</th><th>Availability</th><th>PNR</th><th>Passenger Name</th></tr>\n") != 0) {
        return -1;
    }

    for (seat = 1; seat <= MAX_CONFIRMED_SEATS; seat++) {
        const Ticket *t = railway_find_by_seat(sys, seat);
        if (t != NULL) {
            if (html_buf_append_fmt(buf, "<tr><td>Seat %d</td><td>OCCUPIED</td><td>", seat) != 0) return -1;
            if (html_buf_append_escaped(buf, t->pnr) != 0) return -1;
            if (html_buf_append_str(buf, "</td><td>") != 0) return -1;
            if (html_buf_append_escaped(buf, t->name) != 0) return -1;
            if (html_buf_append_str(buf, "</td></tr>\n") != 0) return -1;
        } else {
            if (html_buf_append_fmt(buf,
                "<tr><td>Seat %d</td><td>AVAILABLE</td><td>-</td><td>-</td></tr>\n",
                seat) != 0) return -1;
        }
    }

    if (html_buf_append_str(buf, "</table>\n") != 0) return -1;
    return append_page_footer(buf);
}

/* Page 2: Book Ticket */
int html_render_book_page(HtmlBuf *buf,
                          const ReservationSystem *sys,
                          const char *message,
                          const Ticket *booked_ticket,
                          int is_error) {
    if (append_page_header(buf, "Book Ticket") != 0) return -1;

    if (html_buf_append_str(buf, "<h2>Book a Ticket</h2>\n") != 0) return -1;
    if (html_buf_append_fmt(buf,
        "<p>Available Confirmed Seats: <strong>%d / %d</strong> | "
        "Available Waiting Slots: <strong>%d / %d</strong></p>\n",
        railway_available_seats(sys), MAX_CONFIRMED_SEATS,
        railway_available_waiting_slots(sys), MAX_WAITING_LIST) != 0) {
        return -1;
    }

    if (message != NULL && message[0] != '\0') {
        if (html_buf_append_fmt(buf, "<p><strong>%s:</strong> ",
                                is_error ? "Error" : "Success") != 0) return -1;
        if (html_buf_append_escaped(buf, message) != 0) return -1;
        if (html_buf_append_str(buf, "</p>\n") != 0) return -1;
    }

    if (booked_ticket != NULL) {
        if (html_buf_append_str(buf, "<h3>Booked Ticket Details</h3>\n") != 0) return -1;
        if (append_ticket_table(buf, booked_ticket) != 0) return -1;
    }

    if (html_buf_append_str(buf,
        "<h3>Passenger Details Form</h3>\n"
        "<form method=\"POST\" action=\"/book\">\n"
        "<table border=\"0\" cellpadding=\"6\">\n"
        "<tr><td><label for=\"name\">Full Name:</label></td>"
        "<td><input type=\"text\" id=\"name\" name=\"name\" maxlength=\"60\" required></td></tr>\n"
        "<tr><td><label for=\"age\">Age (1-120):</label></td>"
        "<td><input type=\"number\" id=\"age\" name=\"age\" min=\"1\" max=\"120\" required></td></tr>\n"
        "<tr><td><label for=\"gender\">Gender:</label></td>"
        "<td><select id=\"gender\" name=\"gender\" required>\n"
        "<option value=\"M\">Male (M)</option>\n"
        "<option value=\"F\">Female (F)</option>\n"
        "<option value=\"O\">Other (O)</option>\n"
        "</select></td></tr>\n"
        "<tr><td></td><td><button type=\"submit\">Book Ticket</button></td></tr>\n"
        "</table>\n"
        "</form>\n") != 0) {
        return -1;
    }

    return append_page_footer(buf);
}

/* Page 3: Cancel Ticket by PNR */
int html_render_cancel_page(HtmlBuf *buf,
                            const ReservationSystem *sys,
                            const char *message,
                            const Ticket *cancelled_ticket,
                            const Ticket *promoted_ticket,
                            int was_promoted,
                            int is_error) {
    if (append_page_header(buf, "Cancel Ticket") != 0) return -1;

    if (html_buf_append_str(buf, "<h2>Cancel Ticket by PNR</h2>\n") != 0) return -1;
    if (html_buf_append_fmt(buf,
        "<p>Current Confirmed: <strong>%d / %d</strong> | "
        "Current Waiting: <strong>%d / %d</strong></p>\n",
        sys->confirmed_count, MAX_CONFIRMED_SEATS,
        sys->waiting.count, MAX_WAITING_LIST) != 0) {
        return -1;
    }

    if (message != NULL && message[0] != '\0') {
        if (html_buf_append_fmt(buf, "<p><strong>%s:</strong> ",
                                is_error ? "Error" : "Cancellation Complete") != 0) return -1;
        if (html_buf_append_escaped(buf, message) != 0) return -1;
        if (html_buf_append_str(buf, "</p>\n") != 0) return -1;
    }

    if (cancelled_ticket != NULL) {
        if (html_buf_append_str(buf, "<h3>Cancelled Ticket</h3>\n") != 0) return -1;
        if (append_ticket_table(buf, cancelled_ticket) != 0) return -1;
    }

    if (was_promoted && promoted_ticket != NULL) {
        if (html_buf_append_str(buf, "<h3>Auto-Promoted Waiting Passenger</h3>\n") != 0) return -1;
        if (html_buf_append_str(buf,
            "<p>The first passenger in the waiting queue has been moved into the freed seat "
            "and remaining waiting positions were updated.</p>\n") != 0) return -1;
        if (append_ticket_table(buf, promoted_ticket) != 0) return -1;
    }

    if (html_buf_append_str(buf,
        "<h3>Enter PNR to Cancel</h3>\n"
        "<form method=\"POST\" action=\"/cancel\">\n"
        "<p><label for=\"pnr\">PNR Number (e.g., PNR1001):</label> "
        "<input type=\"text\" id=\"pnr\" name=\"pnr\" maxlength=\"15\" required> "
        "<button type=\"submit\">Cancel Ticket</button></p>\n"
        "</form>\n") != 0) {
        return -1;
    }

    return append_page_footer(buf);
}

/* Page 4: Search PNR Status */
int html_render_search_page(HtmlBuf *buf,
                            const char *query_pnr,
                            const Ticket *found_ticket,
                            int searched) {
    if (append_page_header(buf, "Search PNR") != 0) return -1;

    if (html_buf_append_str(buf, "<h2>Search Ticket Status by PNR</h2>\n") != 0) return -1;
    if (html_buf_append_str(buf,
        "<form method=\"GET\" action=\"/search\">\n"
        "<p><label for=\"pnr\">PNR Number (e.g., PNR1001):</label> "
        "<input type=\"text\" id=\"pnr\" name=\"pnr\" maxlength=\"15\" value=\"") != 0) {
        return -1;
    }
    if (query_pnr != NULL) {
        if (html_buf_append_escaped(buf, query_pnr) != 0) return -1;
    }
    if (html_buf_append_str(buf,
        "\" required> <button type=\"submit\">Search Status</button></p>\n"
        "</form>\n") != 0) {
        return -1;
    }

    if (searched) {
        if (found_ticket != NULL) {
            if (html_buf_append_str(buf, "<h3>Ticket Found</h3>\n") != 0) return -1;
            if (append_ticket_table(buf, found_ticket) != 0) return -1;
        } else {
            if (html_buf_append_str(buf, "<p><strong>Not Found:</strong> No reservation matches PNR \"") != 0) {
                return -1;
            }
            if (html_buf_append_escaped(buf, query_pnr ? query_pnr : "") != 0) return -1;
            if (html_buf_append_str(buf, "\". Check the PNR format (e.g., PNR1001).</p>\n") != 0) {
                return -1;
            }
        }
    }

    return append_page_footer(buf);
}

/* Page 5: Confirmed List (traverses confirmed singly linked list) */
int html_render_confirmed_list(HtmlBuf *buf, const ReservationSystem *sys) {
    const TicketNode *curr;

    if (append_page_header(buf, "Confirmed List") != 0) return -1;

    if (html_buf_append_fmt(buf,
        "<h2>Confirmed Passenger List (%d / %d Seats)</h2>\n",
        sys->confirmed_count, MAX_CONFIRMED_SEATS) != 0) {
        return -1;
    }

    if (sys->confirmed_head == NULL) {
        if (html_buf_append_str(buf, "<p>No confirmed tickets booked yet.</p>\n") != 0) return -1;
    } else {
        if (html_buf_append_str(buf,
            "<table border=\"1\" cellpadding=\"6\" cellspacing=\"0\">\n"
            "<tr><th>Seat No.</th><th>PNR</th><th>Passenger Name</th>"
            "<th>Age</th><th>Gender</th><th>Status</th></tr>\n") != 0) {
            return -1;
        }

        curr = sys->confirmed_head;
        while (curr != NULL) {
            if (html_buf_append_fmt(buf, "<tr><td>Seat %d</td><td>", curr->ticket.seat_or_pos) != 0) return -1;
            if (html_buf_append_escaped(buf, curr->ticket.pnr) != 0) return -1;
            if (html_buf_append_str(buf, "</td><td>") != 0) return -1;
            if (html_buf_append_escaped(buf, curr->ticket.name) != 0) return -1;
            if (html_buf_append_fmt(buf, "</td><td>%d</td><td>%s</td><td>CONFIRMED</td></tr>\n",
                                    curr->ticket.age, gender_label(curr->ticket.gender)) != 0) {
                return -1;
            }
            curr = curr->next;
        }
        if (html_buf_append_str(buf, "</table>\n") != 0) return -1;
    }

    return append_page_footer(buf);
}

/* Page 6: Waiting List (traverses waiting FIFO linked-list queue) */
int html_render_waiting_list(HtmlBuf *buf, const ReservationSystem *sys) {
    const TicketNode *curr;

    if (append_page_header(buf, "Waiting List") != 0) return -1;

    if (html_buf_append_fmt(buf,
        "<h2>Waiting List Queue (%d / %d Slots, FIFO Order)</h2>\n",
        sys->waiting.count, MAX_WAITING_LIST) != 0) {
        return -1;
    }

    if (sys->waiting.front == NULL) {
        if (html_buf_append_str(buf, "<p>Waiting list is currently empty.</p>\n") != 0) return -1;
    } else {
        if (html_buf_append_str(buf,
            "<table border=\"1\" cellpadding=\"6\" cellspacing=\"0\">\n"
            "<tr><th>Position</th><th>PNR</th><th>Passenger Name</th>"
            "<th>Age</th><th>Gender</th><th>Status</th></tr>\n") != 0) {
            return -1;
        }

        curr = sys->waiting.front;
        while (curr != NULL) {
            if (html_buf_append_fmt(buf, "<tr><td>WL-%d</td><td>", curr->ticket.seat_or_pos) != 0) return -1;
            if (html_buf_append_escaped(buf, curr->ticket.pnr) != 0) return -1;
            if (html_buf_append_str(buf, "</td><td>") != 0) return -1;
            if (html_buf_append_escaped(buf, curr->ticket.name) != 0) return -1;
            if (html_buf_append_fmt(buf, "</td><td>%d</td><td>%s</td><td>WAITING</td></tr>\n",
                                    curr->ticket.age, gender_label(curr->ticket.gender)) != 0) {
                return -1;
            }
            curr = curr->next;
        }
        if (html_buf_append_str(buf, "</table>\n") != 0) return -1;
    }

    return append_page_footer(buf);
}

int html_render_not_found(HtmlBuf *buf, const char *path) {
    if (append_page_header(buf, "404 Not Found") != 0) return -1;
    if (html_buf_append_str(buf, "<h2>404 - Page Not Found</h2>\n<p>Unknown path: ") != 0) return -1;
    if (html_buf_append_escaped(buf, path ? path : "") != 0) return -1;
    if (html_buf_append_str(buf, "</p>\n<p><a href=\"/\">Return to Home</a></p>\n") != 0) return -1;
    return append_page_footer(buf);
}

int html_render_bad_request(HtmlBuf *buf, const char *reason) {
    if (append_page_header(buf, "400 Bad Request") != 0) return -1;
    if (html_buf_append_str(buf, "<h2>400 - Bad Request</h2>\n<p>") != 0) return -1;
    if (html_buf_append_escaped(buf, reason ? reason : "Malformed HTTP request.") != 0) return -1;
    if (html_buf_append_str(buf, "</p>\n<p><a href=\"/\">Return to Home</a></p>\n") != 0) return -1;
    return append_page_footer(buf);
}
