//runtime/runtime.c
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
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

rmx_string rmx_input(rmx_string prompt) {
    if (prompt) fputs(prompt, stdout);
    fflush(stdout);

    char buf[1024];
    if (!fgets(buf, sizeof buf, stdin)) return NULL;
    size_t len = strlen(buf);
    if (len && buf[len-1] == '\n') buf[--len] = 0;
    char *res = malloc(len + 1);
    if (res) memcpy(res, buf, len + 1);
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
    return (char*)ptr + offset * (rmx_int)elem_size;
}

bool rmx_is_null(void *ptr) {
    return ptr == NULL;
}

rmx_int rmx_system(rmx_string cmd) {
    return (rmx_int)system(cmd ? cmd : "");
}

rmx_int rmx_rand(rmx_int max) {
    if (max <= 0) return 0;
    return (rmx_int)(rand() % (int)max);
}

void rmx_end(void) {
    exit(0);
}

void rmx_retain(void *obj)  { (void)obj; }
void rmx_release(void *obj) { (void)obj; }
