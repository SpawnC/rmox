CC       ?= gcc
CCACHE   := $(shell command -v ccache 2>/dev/null)
ifneq ($(CCACHE),)
CC       := $(CCACHE) $(CC)
endif

CFLAGS_COMMON := -Wall -Wextra -std=c11 -Wno-format-truncation \
                 -I src -I src/runtime -I src/backend
CFLAGS   ?= $(CFLAGS_COMMON) -O0 -g
LDFLAGS  ?=

MAKEFLAGS += --no-print-directory

SRC = src/main.c src/lexer.c src/parser.c src/checker.c src/semantic.c src/rmox_float.c \
      src/backend/ir.c src/backend/lower_expr.c src/backend/lower_stmt.c src/backend/emit.c src/backend/opt.c \
      src/runtime/runtime.c src/runtime/dict.c src/runtime/panic.c
OBJ = $(SRC:.c=.o)

.PHONY: all clean test dist fast release

all: rmoxc

rmoxc: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

fast:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O0" rmoxc

release:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O2" clean rmoxc

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

src/main.o src/lexer.o src/parser.o src/checker.o src/semantic.o src/rmox_float.o: src/compiler.h
src/backend/ir.o src/backend/lower_expr.o src/backend/lower_stmt.o src/backend/emit.o src/backend/opt.o: src/compiler.h src/ir.h src/backend/priv.h
src/backend/lower_expr.o src/backend/emit.o: src/rmox_float.h
src/runtime/runtime.o src/runtime/dict.o src/runtime/panic.o: src/compiler.h

clean:
	rm -f $(OBJ) rmoxc a.out a.out.asm *.o src/*.o src/runtime/*.o src/backend/*.o

test: rmoxc
	@NASM="$${NASM:-}" bash ./test.sh

dist: clean
	@tar -czf /tmp/rmox-src.tar.gz --exclude='*.o' --exclude='rmoxc' \
	  -C .. $$(basename $$(pwd))
	@echo "wrote /tmp/rmox-src.tar.gz"
