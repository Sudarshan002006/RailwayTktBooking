# RailTkt - railway booking website written in C99.
# Works on any host that runs Docker containers: Render, Railway, Fly.io, Koyeb ...

# 1) Build stage: compile the C program
FROM gcc:13 AS build
WORKDIR /src
COPY include ./include
COPY src ./src
# libpq = the PostgreSQL client library, used when DATABASE_URL is set
RUN apt-get update && apt-get install -y --no-install-recommends libpq-dev && rm -rf /var/lib/apt/lists/*
RUN gcc -std=c99 -Wall -Wextra -Wpedantic -O2 -DUSE_PG -Iinclude -I"$(pg_config --includedir)" src/*.c -o railtkt -lpq -lm

# 2) Run stage: a small image containing only the compiled program
FROM debian:bookworm-slim
WORKDIR /app
RUN apt-get update && apt-get install -y --no-install-recommends libpq5 ca-certificates && rm -rf /var/lib/apt/lists/*
COPY --from=build /src/railtkt /app/railtkt
# Optional city photos (images/city-<slug>.jpg); without them the program draws its own pictures
COPY images /app/images
RUN mkdir -p /app/data && useradd --system --home /app railtkt && chown -R railtkt /app
USER railtkt

# The host sets PORT; the program then listens on all interfaces.
ENV PORT=8080 \
    DATA_DIR=/app/data
EXPOSE 8080
CMD ["/app/railtkt"]
