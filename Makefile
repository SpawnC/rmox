# Makefile - rMox compiler (rmoxc)
#
# Default path: frontend -> IR -> cute native codegen -> gcc link
#
# File roles (one job each):
#   src/main.c              CLI + pipeline driver
#   src/lexer.c             tokenization
#   src/parser/             AST (util, type, expr, stmt, decl)
#   src/checker.c           names / main / moral rules (not types)
#   src/semantic/           types + symbols (core, expr, stmt)
#   src/backend/ir.c        IR data structures
#   src/backend/lower/      AST -> IR
#   src/backend/opt.c       IR optimizations
#   src/backend/priv.h      shared decls for backend units only
#   runtime: src/backend/cute/runtime/rmox_rt.c + gc_bundle.c (linked into user bins)
#   src/backend/cute/gc/*   GC library sources (bundled via gc_bundle.c)

CC       ?= gcc
CCACHE   := $(shell command -v ccache 2>/dev/null)
ifneq ($(CCACHE),)
CC       := $(CCACHE) $(CC)
endif

# absolute tree root baked in so include <stdio> works even if rmoxc is copied away
RMOX_SRC_ROOT := $(abspath .)
CFLAGS_COMMON := -Wall -Wextra -std=c11 -Wno-format-truncation \
	-I src -I src/backend -I src/backend/cute/include -I src/backend/cute/include/cute \
	-DRMOX_SRC_ROOT=\"$(RMOX_SRC_ROOT)\"
CFLAGS   ?= $(CFLAGS_COMMON) -O0 -g
LDFLAGS  ?=

MAKEFLAGS += --no-print-directory

# Native codegen sources (linked into rmoxc)
NCG_SRC = \
	src/backend/cute/core/utils/buffer.c \
	src/backend/cute/core/utils/arena.c \
	src/backend/cute/core/diagnostics/errors.c \
	src/backend/cute/core/diagnostics/warnings.c \
	src/backend/cute/core/context/context.c \
	src/backend/cute/core/context/target.c \
	src/backend/cute/codegen/machine/registers.c \
	src/backend/cute/codegen/targets/x86_64/encode.c \
	src/backend/cute/codegen/targets/x86_64/registers.c \
	src/backend/cute/codegen/targets/x86_64/abi.c \
	src/backend/cute/codegen/targets/aarch64/encode.c \
	src/backend/cute/codegen/targets/aarch64/calling_convention.c \
	src/backend/cute/codegen/targets/aarch64/abi.c \
	src/backend/cute/codegen/targets/aarch64/registers.c \
	src/backend/cute/codegen/targets/aarch64/target.c \
	src/backend/cute/codegen/machine/target_dispatch.c \
	src/backend/cute/codegen/targets/x86_64/target.c \
	src/backend/cute/codegen/machine/patches.c \
	src/backend/cute/codegen/machine/regalloc.c \
	src/backend/cute/codegen/machine/instruction.c \
	src/backend/cute/codegen/codegen.c \
	src/backend/cute/codegen/lowering/lower.c \
	src/backend/cute/codegen/lowering/lower_frame.c \
	src/backend/cute/codegen/lowering/lower_ops_mem.c \
	src/backend/cute/codegen/lowering/lower_ops_float.c \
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
	src/util.c \
	src/import_resolve.c \
	src/paths.c \
	src/diag.c \
	src/lexer.c \
	src/parser/util.c \
	src/parser/type.c \
	src/parser/expr.c \
	src/parser/stmt.c \
	src/parser/decl.c \
	src/checker.c \
	src/semantic/core.c \
	src/semantic/expr.c \
	src/semantic/stmt.c \
	src/backend/ir.c \
	src/backend/lower/lower_expr.c \
	src/backend/lower/lower_call.c \
	src/backend/lower/lower_binop.c \
	src/backend/lower/lower_support.c \
	src/backend/lower/lower_stmt.c \
	src/backend/lower/lower_func.c \
	src/backend/lower/lower_var.c \
	src/backend/lower/lower_assign.c \
	src/backend/lower/lower_lvalue.c \
	src/backend/lower/ir_driver.c \
	src/backend/opt.c \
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

.PHONY: all clean test dist fast release gc-test constfold-test help bin

all: rmoxc

help:
	@echo "targets: all | fast | release | test | gc-test | constfold-test | clean | dist"
	@echo "rmoxc: native cute backend + optional make gc-test"

rmoxc: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDFLAGS)

fast:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O0" rmoxc

release:
	$(MAKE) -j$$(nproc 2>/dev/null || echo 4) CFLAGS="$(CFLAGS_COMMON) -O2" clean rmoxc

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# header deps (coarse but enough)
src/main.o src/lexer.o src/parser/util.o src/checker.o src/semantic/core.o: src/compiler.h
src/backend/ir.o src/backend/lower/lower_expr.o src/backend/lower/lower_support.o src/backend/lower/lower_stmt.o src/backend/lower/lower_assign.o src/backend/lower/lower_lvalue.o src/backend/opt.o: \
	src/compiler.h src/ir.h src/backend/priv.h

gc-test:
	$(CC) $(CFLAGS_COMMON) -I src/backend/cute/gc -O0 -DGC_SELFTEST_MAIN \
		-o /tmp/gc_selftest $(GC_SRC)
	/tmp/gc_selftest

# Exercise signed boundary cases in the native constant folder.
constfold-test:
	@set -eu; \
	exe=$$(mktemp /tmp/rmox-constfold.XXXXXX); \
	trap 'rm -f "$$exe"' EXIT; \
	$(CC) $(CFLAGS_COMMON) -O2 -fsanitize=undefined -fno-sanitize-recover=undefined \
		tests/constant_folding_overflow.c src/backend/cute/codegen/optimizations/constant_folding.c -o "$$exe"; \
	for name in add_imm sub_imm add_reg sub_reg mul_reg neg shl_overflow shl_negative normal; do \
		printf '%s: ' "$$name"; "$$exe" "$$name"; \
	done



clean:
	rm -f $(OBJ) rmoxc a.out a.out.asm
	find src -name '*.o' -delete 2>/dev/null || true
	rm -f /tmp/gc_selftest

test: rmoxc
	bash ./test.sh

dist: clean
	@tar -czf /tmp/rmox-src.tar.gz --exclude='*.o' --exclude='rmoxc' \
		-C .. $$(basename $$(pwd))
	@echo "wrote /tmp/rmox-src.tar.gz"

# install rmh helper (optional)
install-rmh:
	install -m 755 tools/rmh/rmh.sh $(DESTDIR)/usr/local/bin/rmh


# copy host compiler into rMoxbin/ for prebuilt downloads
.PHONY: bin bin-aarch64
bin: rmoxc
	mkdir -p rMoxbin/x86_64
	cp -f rmoxc rMoxbin/x86_64/rmoxc
	chmod +x rMoxbin/x86_64/rmoxc
	@echo "updated rMoxbin/x86_64/rmoxc"

# cross-build aarch64 host rmoxc (needs gcc-aarch64-linux-gnu)
bin-aarch64:
	@command -v aarch64-linux-gnu-gcc >/dev/null || { echo "install gcc-aarch64-linux-gnu"; exit 1; }
	bash tools/build_aarch64_bin.sh

# aarch64 encode + in-process emu (no qemu / no cross-gcc needed)
.PHONY: test-a64
test-a64:
	$(CC) -std=c11 -O0 -g -Wall -Wno-unused-variable \
	  -I src/backend/cute/include -I src/backend/cute/include/cute -I src/backend/cute/tests \
	  src/backend/cute/tests/test_native_a64.c \
	  src/backend/cute/tests/a64emu.c \
	  src/backend/cute/codegen/targets/aarch64/encode.c \
	  src/backend/cute/core/utils/buffer.c \
	  -o /tmp/test_native_a64
	/tmp/test_native_a64
