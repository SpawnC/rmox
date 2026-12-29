//util.c
//shared alloc helpers used by the driver and frontend.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "compiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *xmalloc(size_t size) {
    void *p = malloc(size);
    if (!p) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}

void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size);
    if (!p && size) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}

char *strndup_own(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void arena_init(Arena *a) {
    if (!a) return;
    memset(a, 0, sizeof(*a));
}

void *arena_alloc(Arena *a, size_t size) {
    if (!a) return xmalloc(size);
    if (size == 0) size = 1;
    size = (size + 7u) & ~((size_t)7u);
    if (a->nblocks == 0 || a->used[a->nblocks - 1] + size > RMOX_ARENA_BLOCK) {
        if (a->nblocks >= 64) {
            fprintf(stderr, "rmoxc: arena exhausted\n");
            exit(1);
        }
        size_t blk = size > RMOX_ARENA_BLOCK ? size : (size_t)RMOX_ARENA_BLOCK;
        a->blocks[a->nblocks] = xmalloc(blk);
        a->used[a->nblocks] = 0;
        a->nblocks++;
        if (blk > (size_t)RMOX_ARENA_BLOCK) {
            a->used[a->nblocks - 1] = blk;
            return a->blocks[a->nblocks - 1];
        }
    }
    int b = a->nblocks - 1;
    void *p = a->blocks[b] + a->used[b];
    a->used[b] += size;
    return p;
}

char *arena_strndup(Arena *a, const char *s, size_t n) {
    char *p = arena_alloc(a, n + 1);
    if (s && n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void arena_reset(Arena *a) {
    if (!a) return;
    for (int i = 0; i < a->nblocks; i++) {
        free(a->blocks[i]);
        a->blocks[i] = NULL;
        a->used[i] = 0;
    }
    a->nblocks = 0;
}

char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "error: cannot open source file '%s'\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        fprintf(stderr, "error: cannot seek source file '%s'\n", path);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        fprintf(stderr, "error: cannot tell size of '%s'\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = xmalloc((size_t)size + 1);
    size_t nread = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (nread != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[size] = '\0';
    return buf;
}

