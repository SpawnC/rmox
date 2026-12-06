CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -std=c11 -Wno-format-truncation -I src -I src/runtime -g
LDFLAGS  ?=

SRC = src/main.c src/lexer.c src/parser.c src/checker.c src/semantic.c src/ir.c src/rmox_float.c \
      src/runtime/runtime.c src/runtime/dict.c src/runtime/panic.c
OBJ = $(SRC:.c=.o)

.PHONY: all clean test dist

all: rmoxc

rmoxc: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

%.o: %.c src/compiler.h
	$(CC) $(CFLAGS) -c $< -o $@

src/ir.o: src/ir.h

clean:
	rm -f $(OBJ) rmoxc a.out a.out.asm *.o src/*.o src/runtime/*.o

test:
	@$(CC) $(CFLAGS) -o /tmp/rmoxc $(SRC) $(LDFLAGS)
	@NASM="$${NASM:-}" bash ./test.sh

dist: clean
	@tar -czf /tmp/rmox-1.0-src.tar.gz --exclude='*.o' --exclude='rmoxc' \
	  -C .. $$(basename $$(pwd))
	@echo "wrote /tmp/rmox-1.0-src.tar.gz"
