====================================================================
EXPRESS 12001 - RAILWAY RESERVATION WAITING LIST (PURE C99 PROJECT)
====================================================================

Overview
--------
A complete college Data Structures project written strictly in C99.
- Singly Linked List for Confirmed Tickets (10 seats: Seat 1 to 10)
- FIFO Linked-List Queue for Waiting List (max 5 slots: WL-1 to WL-5)
- Plain-text pipe-delimited persistence in tickets.txt
- Cross-platform HTTP/1.1 socket server at http://localhost:8080
- Basic HTML pages generated strictly from C strings (no JS/CSS/SQL)

Compile & Run on Linux (GCC)
----------------------------
gcc -std=c99 -Wall -Wextra -Iinclude \
    src/main.c src/railway.c src/storage.c src/html_render.c src/http_server.c \
    -o railway_server
./railway_server

Compile & Run on Windows (GCC / MinGW)
--------------------------------------
gcc -std=c99 -Wall -Wextra -Iinclude ^
    src/main.c src/railway.c src/storage.c src/html_render.c src/http_server.c ^
    -o railway_server.exe -lws2_32
railway_server.exe

Then open http://localhost:8080 in any web browser.
Press Ctrl+C in the terminal to stop the server cleanly and free all memory.
