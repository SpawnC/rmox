//runtime.c

//role: host-side runtime used by some tool paths and tests.
//print, input, and raw allocation helpers (C implementation).
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <stdint.h>
#include <limits.h>
#include <errno.h>

void rmx_print(rmx_string s) {
    if (s) fputs(s, stdout);
}

void rmx_print_int(rmx_int v) {
    printf("%lld", (long long)v);
}

void rmx_print_str(rmx_string s) {
    rmx_print(s);
}

void rmx_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

//read full line; if longer than one fgets chunk, keep reading and discard rest of line into result growth

rmx_string rmx_input(rmx_string prompt) {
    if (prompt) fputs(prompt, stdout);
    fflush(stdout);

    size_t cap = 256, len = 0;
    char *res = malloc(cap);
    if (!res) return NULL;
    res[0] = 0;

    for (;;) {
        if (len + 128 >= cap) {
            size_t ncap = cap * 2;
            char *n = realloc(res, ncap);
            if (!n) { free(res); return NULL; }
            res = n;
            cap = ncap;
        }
        if (!fgets(res + len, (int)(cap - len), stdin)) {
            if (len == 0) { free(res); return NULL; }
            break;
        }
        len = strlen(res);
        if (len > 0 && res[len - 1] == '\n') {
            res[--len] = 0;
            if (len > 0 && res[len - 1] == '\r') res[--len] = 0;
            break;
        }
        //line not finished - continue reading into grown buffer

    }
    return res;
}

void* rmx_raw_alloc(size_t size) {
    void *p = malloc(size);
    if (!p) rmx_panic("out of memory");
    return p;
}

void rmx_raw_free(void *ptr) {
    free(ptr);
}

void* rmx_raw_realloc(void *ptr, size_t new_size) {
    void *p = realloc(ptr, new_size);
    if (!p && new_size) rmx_panic("out of memory");
    return p;
}

void* rmx_add(void *ptr, rmx_int offset, size_t elem_size) {
    if (!ptr) return NULL;
    //unsigned mul to avoid signed overflow UB

    uint64_t off = (uint64_t)(int64_t)offset;
    uint64_t es = (uint64_t)elem_size;
    uint64_t bytes = off * es;
    return (char *)ptr + (ptrdiff_t)(int64_t)bytes;
}

bool rmx_is_null(void *ptr) {
    return ptr == NULL;
}

rmx_int rmx_system(rmx_string cmd) {
    return (rmx_int)system(cmd ? cmd : "");
}

rmx_int rmx_rand(rmx_int max) {
    if (max <= 0) return 0;
    //use 64-bit safe modulo

    if (max > (rmx_int)INT_MAX) {
        //fall back to rejection sampling on full rand range

        uint64_t m = (uint64_t)max;
        uint64_t x = ((uint64_t)rand() << 31) ^ (uint64_t)rand();
        return (rmx_int)(x % m);
    }
    return (rmx_int)(rand() % (int)max);
}

void rmx_end(void) {
    exit(0);
}

void rmx_retain(void *obj)  { (void)obj; }
void rmx_release(void *obj) { (void)obj; }
