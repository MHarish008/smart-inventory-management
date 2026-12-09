CFLAGS  ?= -Wall -Wextra -std=c11 -O2
CGI_DIR  = cgi-bin

BACKEND_SRCS = backend/main.c \
               backend/storage.c \
               backend/cgi_utils.c \
               backend/auth.c \
               backend/product.c \
               backend/stock.c \
               backend/sales.c \
               backend/reports.c

ifeq ($(OS),Windows_NT)
    CC          = gcc
    CGI_EXT     = .cgi
    EXE_EXT     = .exe
    CFLAGS     += -D__USE_MINGW_ANSI_STDIO=1
    CGI_LDFLAGS = -static -ladvapi32
    SRV_LDFLAGS = -static -lws2_32
    MKDIR_P     = if not exist "$(CGI_DIR)" mkdir "$(CGI_DIR)"
    RM_RF       = if exist "$(CGI_DIR)" rmdir /s /q "$(CGI_DIR)" & if exist "inventory_server.exe" del /f /q "inventory_server.exe"
else
    CC         ?= gcc
    CGI_EXT     = .cgi
    EXE_EXT     =
    CGI_LDFLAGS = -lm
    SRV_LDFLAGS =
    MKDIR_P     = mkdir -p $(CGI_DIR)
    RM_RF       = rm -rf $(CGI_DIR) inventory_server
endif

CGI_BIN = $(CGI_DIR)/inventory$(CGI_EXT)
SRV_BIN = inventory_server$(EXE_EXT)

.PHONY: all cgi server seed run clean docker-build docker-run

all: cgi server

cgi:
	$(MKDIR_P)
	$(CC) $(CFLAGS) $(BACKEND_SRCS) -o $(CGI_BIN) $(CGI_LDFLAGS)

server:
	$(CC) $(CFLAGS) backend/server.c -o $(SRV_BIN) $(SRV_LDFLAGS)

seed: cgi
	./$(CGI_BIN) --seed

run: all seed
	./$(SRV_BIN)

docker-build:
	docker build -t smart-inventory .

docker-run:
	docker run --rm -p 10000:10000 -e PORT=10000 -e INVENTORY_DATA_DIR=/var/data -v smart_inventory_data:/var/data smart-inventory

clean:
	$(RM_RF)
