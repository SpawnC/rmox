//panic.c
//Role: runtime panic and error reporting functions.

#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>

void rmx_panic(const char *msg) {
    fprintf(stderr, "rMox panic: %s\n", msg ? msg : "(unknown)");
    abort();
}

void rmx_panic_divzero(void) {
    rmx_panic("division by zero");
}

void rmx_panic_null(void) {
    rmx_panic("null pointer dereference");
}

void rmx_panic_bounds(rmx_int index, rmx_int size) {
    fprintf(stderr, "rMox panic: index %lld out of bounds (size %lld)\n",
            (long long)index, (long long)size);
    abort();
}

void rmx_error(rmx_string msg) {
    fprintf(stderr, "rMox error: %s\n", msg ? msg : "(unknown)");
}
