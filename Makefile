CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -Wpedantic -O2 -Iinclude
SRCS    = src/main.c src/util.c src/sha256.c src/rail.c src/auth.c src/store.c src/db.c \
          src/server.c src/style.c src/art.c src/pdf.c src/pages.c
HDRS    = $(wildcard include/*.h)

ifeq ($(OS),Windows_NT)
    TARGET  = railtkt.exe
    LDLIBS  = -lws2_32 -lm
else
    TARGET  = railtkt
    LDLIBS  = -lm
endif

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(LDLIBS)

run: $(TARGET)
	./$(TARGET)

clean:
	-rm -f railtkt railtkt.exe

.PHONY: all run clean
