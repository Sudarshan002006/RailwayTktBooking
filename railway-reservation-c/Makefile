CC = gcc
CFLAGS = -std=c99 -Wall -Wextra -Wpedantic -Iinclude
SRCS = src/main.c src/railway.c src/storage.c src/html_render.c src/http_server.c

ifeq ($(OS),Windows_NT)
	TARGET = railway_server.exe
	LDFLAGS = -lws2_32
	RM = del /Q
else
	TARGET = railway_server
	LDFLAGS =
	RM = rm -f
endif

all: $(TARGET)

$(TARGET): $(SRCS) include/railway.h include/storage.h include/html_render.h include/http_server.h
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(LDFLAGS)

clean:
	$(RM) $(TARGET)
