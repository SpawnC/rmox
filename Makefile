# Makefile - rMox compiler (rmoxc)
#
# Default path: lexer -> parser -> checker -> semantic -> IR lower -> opt -> emit (NASM) -> ld
# Experimental src/backend/cute/ (native codegen + gc) is NOT linked into rmoxc yet.
#
# File roles (one job each):
#   src/main.c              CLI + pipeline driver
#   src/lexer.c             tokenization
#   src/parser.c            AST only
#   src/checker.c           names / main / moral rules (not types)
#   src/semantic.c          types + symbols
#   src/rmox_float.c        float const helpers
#   src/backend/ir.c        IR data structures
#   src/backend/lower_expr.c  expressions -> IR
#   src/backend/lower_stmt.c  statements -> IR
#   src/backend/opt.c       IR optimizations
#   src/backend/emit.c      IR -> NASM text
#   src/backend/priv.h      shared decls for backend units only (not a .c, not the build)
#   src/runtime/*.c         runtime for generated programs
#   src/backend/cute/gc/*   standalone GC library (make gc-test)

CC       ?= gcc
CCACHE   := $(shell command -v ccache 2>/dev/null)
ifneq ($(CCACHE),)
CC       := $(CCACHE) $(CC)
endif

CFLAGS_COMMON := -Wall -Wextra -std=c11 -Wno-format-truncation \
	-I src -I src/runtime -I src/backend -I src/backend/cute/include -I src/backend/cute/include/cute
CFLAGS   ?= $(CFLAGS_COMMON) -O0 -g
LDFLAGS  ?=

MAKEFLAGS += --no-print-directory

# Experimental native codegen (static lib / tests only; not linked into default rmoxc)
NCG_SRC = \
	src/backend/cute/core/utils/buffer.c \
	src/backend/cute/core/utils/arena.c \
	src/backend/cute/core/diagnostics/errors.c \
	src/backend/cute/core/context/context.c \
	src/backend/cute/core/context/target.c \
	src/backend/cute/codegen/machine/registers.c \
	src/backend/cute/codegen/targets/x86_64/encode.c \
	src/backend/cute/codegen/targets/aarch64/encode.c \
	src/backend/cute/codegen/targets/aarch64/instructions.c \
	src/backend/cute/codegen/targets/aarch64/encoding.c \
	src/backend/cute/codegen/targets/aarch64/calling_convention.c \
	src/backend/cute/codegen/targets/aarch64/abi.c \
	src/backend/cute/codegen/targets/aarch64/target.c \
	src/backend/cute/codegen/targets/aarch64/registers.c \
	src/backend/cute/codegen/machine/target_dispatch.c \
	src/backend/cute/codegen/targets/x86_64/target.c \
	src/backend/cute/codegen/machine/patches.c \
	src/backend/cute/codegen/machine/regalloc.c \
	src/backend/cute/codegen/machine/instruction.c \
	src/backend/cute/codegen/targets/x86_64/registers.c \
	src/backend/cute/codegen/targets/x86_64/abi.c \
	src/backend/cute/codegen/codegen.c \
	src/backend/cute/codegen/lowering/lower.c \
	src/backend/cute/codegen/lowering/asm_native.c \
	src/backend/cute/codegen/optimizations/peephole.c \
	src/backend/cute/codegen/optimizations/constant_folding.c \
	src/backend/cute/codegen/optimizations/dead_code.c \
	src/backend/cute/codegen/machine/addressing.c \
	src/backend/cute/object/formats/elf/elf_writer.c \
	src/backend/cute/object/sections.c \
	src/backend/cute/object/symbols.c \
	src/backend/cute/object/relocations.c \
	src/backend/cute/core/utils/vector.c \
	src/backend/cute/core/utils/hashmap.c \
	src/backend/cute/core/types/alignment.c \
	src/backend/cute/core/types/layout.c \
	src/backend/cute/core/types/types.c


SRC = \
	src/main.c \
	src/lexer.c \
	src/parser.c \
	src/checker.c \
	src/semantic.c \
	src/rmox_float.c \
	src/backend/ir.c \
	src/backend/lower_expr.c \
	src/backend/lower_stmt.c \
	src/backend/emit.c \
	src/backend/opt.c \
	src/runtime/runtime.c \
	src/runtime/dict.c \
	src/runtime/panic.c \
	src/backend/ncg_native.c \
	$(NCG_SRC)

OBJ = $(SRC:.c=.o)


GC_SRC = \
	src/backend/cute/gc/heap.c \
	src/backend/cute/gc/alloc.c \
	src/backend/cute/gc/roots.c \
	src/backend/cute/gc/typeinfo.c \
	src/backend/cute/gc/mark.c \
	src/backend/cute/gc/sweep.c \
	src/backend/cute/gc/collect.c \
	src/backend/cute/gc/policy.c \
	src/backend/cute/gc/api.c \
	src/backend/cute/gc/barriers.c \
	src/backend/cute/gc/debug.c \
	src/backend/cute/gc/selftest.c

.PHONY: all clean test dist fast release gc-test cute-test help

all: rmoxc

help:
	@echo "targets: all | fast | release | test | gc-test | cute-test | clean | dist"
	@echo "rmoxc links only SRC above; cute/codegen and cute/gc are experimental"

rmoxc: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

fast:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O0" rmoxc

release:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O2" clean rmoxc

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# header deps (coarse but enough)
src/main.o src/lexer.o src/parser.o src/checker.o src/semantic.o src/rmox_float.o: src/compiler.h
src/backend/ir.o src/backend/lower_expr.o src/backend/lower_stmt.o src/backend/emit.o src/backend/opt.o: \
	src/compiler.h src/ir.h src/backend/priv.h
src/backend/lower_expr.o src/backend/emit.o: src/rmox_float.h
src/runtime/runtime.o src/runtime/dict.o src/runtime/panic.o: src/runtime/runtime.h

gc-test:
	$(CC) $(CFLAGS_COMMON) -I src/backend/cute/gc -O0 -DGC_SELFTEST_MAIN \
		-o /tmp/gc_selftest $(GC_SRC)
	/tmp/gc_selftest

cute-test:
	$(CC) $(CFLAGS_COMMON) -I src -I src/backend/cute/include -I src/backend/cute/include/cute -O0 -D_POSIX_C_SOURCE=200809L \
		-o /tmp/ncg_encode_test $(NCG_SRC) src/backend/cute/tests/codegen/test_encode.c
	/tmp/ncg_encode_test
	$(CC) $(CFLAGS_COMMON) -I src -I src/backend/cute/include -I src/backend/cute/include/cute -O0 -D_POSIX_C_SOURCE=200809L \
		-o /tmp/ncg_lower_test $(NCG_SRC) src/backend/cute/tests/codegen/test_lower.c
	/tmp/ncg_lower_test

clean:
	rm -f $(OBJ) rmoxc a.out a.out.asm
	rm -f src/*.o src/runtime/*.o src/backend/*.o
	rm -f src/backend/cute/gc/*.o /tmp/gc_selftest

test: rmoxc
	@NASM="$${NASM:-}" bash ./test.sh

dist: clean
	@tar -czf /tmp/rmox-src.tar.gz --exclude='*.o' --exclude='rmoxc' \
		-C .. $$(basename $$(pwd))
	@echo "wrote /tmp/rmox-src.tar.gz"

# install rmh helper (optional)
install-rmh:
	install -m 755 tools/rmh/rmh.sh $(DESTDIR)/usr/local/bin/rmh
