# RailTkt — Railway Ticket Booking Website in Pure C

A complete railway reservation website written **entirely in C99**.
The C program is its own web server: it opens a socket, reads browser
requests, and builds every page itself. There are no `.html`, `.css` or
`.js` files, no frameworks, no database and no other language anywhere in
the project.

## Features

| For passengers | For the admin (station master) |
|---|---|
| Search trains between stations on any date | Dashboard: revenue, tickets, CNF/WL counts, users |
| Live availability per class (AVAILABLE n / WL n / REGRET) | Add new trains (route, timings, days, classes, fares) |
| Book up to 6 passengers with a review-and-pay step | Enable / disable trains |
| Automatic berth allocation (coach / berth / LB-MB-UB) | Reservation chart showing the linked list and the queue |
| Waiting list with automatic promotion on cancellation | Latest bookings and user list |
| E-ticket styled as a boarding pass, printable with Ctrl+P | |
| Public PNR status (names hidden) | |
| Partial or full cancellation with refund rules | |
| Sign up, log in, change password, "My trips" | |

## Build and run

Requirements: `gcc` (MinGW-w64 on Windows, or any gcc/clang on Linux/macOS).

**Windows**

```
gcc -std=c99 -Wall -Wextra -Wpedantic -O2 -Iinclude src/*.c -o railtkt.exe -lws2_32
railtkt.exe
```

**Linux / macOS**

```
gcc -std=c99 -Wall -Wextra -Wpedantic -O2 -Iinclude src/*.c -o railtkt
./railtkt
```

Or simply run `make` and then `make run`.

Open **http://localhost:8080** in your browser. To use another port, pass it
as an argument: `railtkt.exe 9090`. Press **Ctrl+C** to stop. All data is
saved automatically.

On the first run the program creates:

- a starter timetable of 14 trains
- an admin account: username **admin**, password **admin123**. Change it from the Account page.

The **Taj Demo Express (10001 / 10002, New Delhi ⇄ Agra)** has only 4 SL and
2 3A berths, so you can see the waiting list fill up and get promoted quickly.

## Project structure

```
include/            header files
  model.h           all data types (Train, Booking, Inventory, User, ...)
  rail.h            booking engine API
  auth.h            accounts and sessions API
  store.h           file storage API
  server.h          HTTP server API
  util.h            string buffer, form and date helpers
  sha256.h          SHA-256 hashing
  pages.h           page generator API
src/
  main.c            program entry point
  rail.c            trains, seat inventory, booking, cancellation, refunds
  auth.c            registration, login, password hashing, sessions
  store.c           load/save text files and the starter data
  server.c          HTTP/1.1 server on raw sockets (Winsock / BSD)
  pages.c           router and every page of the site
  style.c           the visual theme, emitted by C
  util.c            helpers
  sha256.c          SHA-256 implementation
data/               created at runtime (trains.txt, users.txt, bookings.txt)
```

## Data structures

| Structure | Where | Purpose |
|---|---|---|
| Array of `Train` | `App.trains` | Timetable |
| Singly linked list of `Booking` | `App.bk_head → … → bk_tail` | Every PNR, in booking order |
| Singly linked list of `Inventory` | `App.inv` | One node per (train, date, class) |
| **Sorted singly linked list** of `SeatNode` | `Inventory.confirmed` | Confirmed passengers ordered by berth number. The first gap is the lowest free berth. |
| **FIFO queue** of `SeatNode` (front/rear pointers) | `Inventory.wfront / wrear` | Waiting list: new passengers are enqueued at the rear |
| Array of `User`, table of `Session` | `App.users`, `App.sessions` | Accounts and logins |

**Cancellation algorithm**

1. Remove the passenger's node from the confirmed list and note the freed berth.
2. Dequeue the node at the **front** of the waiting queue.
3. Give it the freed berth and insert it back into the sorted confirmed list.
4. Renumber the remaining waiting positions (WL 1, WL 2, ...).

The admin's **Reservation chart** page shows both structures exactly as they
are stored in memory, including the head, front and rear nodes.

## Refund rules

| When cancelled | Refund |
|---|---|
| Waiting-list ticket | Fare − ₹60 |
| Confirmed, more than 48 h before departure | Fare − flat class fee (SL ₹120, 3A/CC ₹180, 2A ₹200, 1A ₹240, 2S ₹60) |
| Confirmed, 12–48 h before | 75 % of fare |
| Confirmed, 4–12 h before | 50 % of fare |
| Confirmed, under 4 h | No refund |

## Security notes

- Passwords are stored as a random salt plus SHA-256, iterated 5000 times. The plain password is never saved.
- Login uses a random 64-character session token in an `HttpOnly`, `SameSite=Strict` cookie.
- All user text is HTML-escaped before it is shown, and every input is validated.
- The server only listens on `localhost`, so other computers cannot reach it.
- Payment is simulated. This is a college project, not a real ticketing service.
