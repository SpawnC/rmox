//buffer.c
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "../../include/cute/machine.h"

void ncg_buf_init(NcgBuf *b) {
    if (!b) return;
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void ncg_buf_free(NcgBuf *b) {
    if (!b) return;
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}

void ncg_buf_clear(NcgBuf *b) {
    if (!b) return;
    b->len = 0;
}

void ncg_buf_reserve(NcgBuf *b, size_t need) {
    if (!b) return;
    if (b->cap >= need) return;
    size_t ncap = b->cap ? b->cap : 64;
    while (ncap < need) ncap *= 2;
    uint8_t *p = (uint8_t *)realloc(b->data, ncap);
    if (!p) {
        fprintf(stderr, "cute: out of memory\n");
        abort();
    }
    b->data = p;
    b->cap = ncap;
}

void ncg_buf_u8(NcgBuf *b, uint8_t v) {
    ncg_buf_reserve(b, b->len + 1);
    b->data[b->len++] = v;
}

void ncg_buf_bytes(NcgBuf *b, const void *p, size_t n) {
    if (!n) return;
    ncg_buf_reserve(b, b->len + n);
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

void ncg_buf_u32(NcgBuf *b, uint32_t v) {
    ncg_buf_bytes(b, &v, 4);
}

void ncg_buf_u64(NcgBuf *b, uint64_t v) {
    ncg_buf_bytes(b, &v, 8);
}

void ncg_buf_i32(NcgBuf *b, int32_t v) {
    ncg_buf_u32(b, (uint32_t)v);
}

void ncg_buf_i64(NcgBuf *b, int64_t v) {
    ncg_buf_u64(b, (uint64_t)v);
}

char *ncg_strdup(const char *s) {
    if (!s) s = "";
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (!p) abort();
    memcpy(p, s, n);
    return p;
}
