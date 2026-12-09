# Stage 1: Compile C backend and HTTP+CGI server using GCC
FROM gcc:13-bookworm AS builder

WORKDIR /build
COPY backend/ ./backend/
COPY Makefile ./

RUN make all

# Stage 2: Minimal production runtime
FROM debian:bookworm-slim

RUN apt-get update \
    && apt-get install -y --no-install-recommends curl ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=builder /build/cgi-bin/ ./cgi-bin/
COPY --from=builder /build/inventory_server ./inventory_server
COPY frontend/ ./frontend/
COPY data/ ./data/

RUN mkdir -p /var/data \
    && chmod 755 /app/cgi-bin/inventory.cgi /app/inventory_server

ENV PORT=10000
ENV INVENTORY_DATA_DIR=/app/data

EXPOSE 10000

HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
    CMD curl -fsS "http://127.0.0.1:${PORT}/health" || exit 1

CMD ["sh", "-c", "./cgi-bin/inventory.cgi --seed && exec ./inventory_server"]
