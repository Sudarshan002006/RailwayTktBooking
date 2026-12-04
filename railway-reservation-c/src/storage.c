#include "storage.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Strip trailing newline and carriage return characters */
static void strip_line_ending(char *line) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[len - 1] = '\0';
        len--;
    }
}

/* Parse a strictly positive integer from a string; returns 1 on success */
static int parse_int_strict(const char *str, int *out_val) {
    char *endptr = NULL;
    long val;

    if (str == NULL || *str == '\0' || out_val == NULL) {
        return 0;
    }
    val = strtol(str, &endptr, 10);
    if (endptr == str || *endptr != '\0' || val < 0 || val > 1000000000L) {
        return 0;
    }
    *out_val = (int)val;
    return 1;
}

/* Split a pipe-delimited line into up to max_fields pointers in-place */
static int split_pipe_fields(char *line, char *fields[], int max_fields) {
    int count = 0;
    char *p = line;

    if (line == NULL || max_fields <= 0) {
        return 0;
    }

    fields[count++] = p;
    while (*p != '\0' && count < max_fields) {
        if (*p == '|') {
            *p = '\0';
            fields[count++] = p + 1;
        }
        p++;
    }
    return count;
}

int storage_load(ReservationSystem *sys, const char *filepath) {
    FILE *fp;
    char line[256];

    if (sys == NULL || filepath == NULL) {
        return -1;
    }

    fp = fopen(filepath, "r");
    if (fp == NULL) {
        /* First run: data file does not exist yet */
        return 0;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        char *fields[6];
        int nfields;

        strip_line_ending(line);
        if (line[0] == '\0' || line[0] == '#') {
            continue;
        }

        /* Header line: NEXT_PNR|<number> */
        if (strncmp(line, "NEXT_PNR|", 9) == 0) {
            int seq = 0;
            if (parse_int_strict(line + 9, &seq) && seq >= 1001) {
                if (seq > sys->next_pnr_seq) {
                    sys->next_pnr_seq = seq;
                }
            }
            continue;
        }

        /* Record line: STATUS|PNR|NAME|AGE|GENDER|SEAT_OR_POS */
        nfields = split_pipe_fields(line, fields, 6);
        if (nfields == 6) {
            Ticket t;
            int age = 0;
            int seat_or_pos = 0;
            int pnr_num = 0;
            char gender = '\0';

            memset(&t, 0, sizeof(t));
            if (!railway_normalize_pnr(fields[1], t.pnr, sizeof(t.pnr))) {
                continue;
            }
            if (!railway_validate_name(fields[2], t.name, sizeof(t.name))) {
                continue;
            }
            if (!parse_int_strict(fields[3], &age) || !railway_validate_age(age)) {
                continue;
            }
            if (!railway_validate_gender(fields[4], &gender)) {
                continue;
            }
            if (!parse_int_strict(fields[5], &seat_or_pos)) {
                continue;
            }

            /* Avoid duplicate PNRs if file was manually edited */
            if (railway_find_by_pnr(sys, t.pnr) != NULL) {
                continue;
            }

            t.age = age;
            t.gender = gender;
            t.seat_or_pos = seat_or_pos;

            if (strcmp(fields[0], "CONFIRMED") == 0) {
                if (seat_or_pos >= 1 && seat_or_pos <= MAX_CONFIRMED_SEATS &&
                    !railway_is_seat_occupied(sys, seat_or_pos)) {
                    t.status = STATUS_CONFIRMED;
                    if (railway_insert_confirmed_node(sys, &t) != 0) {
                        fclose(fp);
                        return -1;
                    }
                }
            } else if (strcmp(fields[0], "WAITING") == 0) {
                if (sys->waiting.count < MAX_WAITING_LIST) {
                    t.status = STATUS_WAITING;
                    if (railway_enqueue_waiting_node(sys, &t) != 0) {
                        fclose(fp);
                        return -1;
                    }
                }
            }

            /* Keep next_pnr_seq strictly greater than any loaded PNR number */
            if (parse_int_strict(t.pnr + 3, &pnr_num) && pnr_num >= sys->next_pnr_seq) {
                sys->next_pnr_seq = pnr_num + 1;
            }
        }
    }

    fclose(fp);
    railway_reindex_waiting(&sys->waiting);
    return 0;
}

int storage_save(const ReservationSystem *sys, const char *filepath) {
    char tmp_path[256];
    FILE *fp;
    const TicketNode *curr;
    int written;

    if (sys == NULL || filepath == NULL) {
        return -1;
    }

    written = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", filepath);
    if (written < 0 || (size_t)written >= sizeof(tmp_path)) {
        return -1;
    }

    fp = fopen(tmp_path, "w");
    if (fp == NULL) {
        return -1;
    }

    /* Line 1: sequence counter so new PNRs never collide after restart */
    fprintf(fp, "NEXT_PNR|%d\n", sys->next_pnr_seq);

    /* Confirmed tickets from singly linked list */
    curr = sys->confirmed_head;
    while (curr != NULL) {
        fprintf(fp,
                "CONFIRMED|%s|%s|%d|%c|%d\n",
                curr->ticket.pnr,
                curr->ticket.name,
                curr->ticket.age,
                curr->ticket.gender,
                curr->ticket.seat_or_pos);
        curr = curr->next;
    }

    /* Waiting tickets in exact FIFO queue order */
    curr = sys->waiting.front;
    while (curr != NULL) {
        fprintf(fp,
                "WAITING|%s|%s|%d|%c|%d\n",
                curr->ticket.pnr,
                curr->ticket.name,
                curr->ticket.age,
                curr->ticket.gender,
                curr->ticket.seat_or_pos);
        curr = curr->next;
    }

    if (fflush(fp) != 0 || ferror(fp)) {
        fclose(fp);
        remove(tmp_path);
        return -1;
    }
    fclose(fp);

#ifdef _WIN32
    /* On Windows, rename fails if destination already exists */
    remove(filepath);
#endif
    if (rename(tmp_path, filepath) != 0) {
        remove(tmp_path);
        return -1;
    }

    return 0;
}
