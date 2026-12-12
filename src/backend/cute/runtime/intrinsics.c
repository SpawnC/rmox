//intrinsics.c
//helpers that -native code may call once external symbols are wired

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

int64_t ncg_rt_strlen(const char *s) {
    if (!s) return 0;
    return (int64_t)strlen(s);
}

int64_t ncg_rt_strcmp(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    return (int64_t)strcmp(a, b);
}

void ncg_rt_memcpy(void *dst, const void *src, int64_t n) {
    if (dst && src && n > 0) memcpy(dst, src, (size_t)n);
}

void ncg_rt_memset(void *dst, int v, int64_t n) {
    if (dst && n > 0) memset(dst, v, (size_t)n);
}

void *ncg_rt_malloc(int64_t n) {
    if (n <= 0) return 0;
    return malloc((size_t)n);
}

void ncg_rt_free(void *p) {
    free(p);
}

void ncg_rt_abort(void) {
    abort();
}

//print signed integer to stderr (debug aid)
void ncg_rt_print_i64(int64_t v) {
    fprintf(stderr, "%lld\n", (long long)v);
}

void ncg_rt_print_cstr(const char *s) {
    if (s) fputs(s, stderr);
}
