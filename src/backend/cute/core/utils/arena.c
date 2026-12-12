//arena.c
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct NcgArenaBlock {
    struct NcgArenaBlock *next;
    size_t cap;
    size_t used;
    uint8_t data[];
} NcgArenaBlock;

typedef struct NcgArena {
    NcgArenaBlock *head;
    size_t block_size;
    size_t total;
} NcgArena;

static NcgArenaBlock *arena_block_new(size_t cap) {
    NcgArenaBlock *b = (NcgArenaBlock *)malloc(sizeof(NcgArenaBlock) + cap);
    if (!b) abort();
    b->next = NULL;
    b->cap = cap;
    b->used = 0;
    return b;
}

void *ncg_arena_create(size_t block_size) {
    NcgArena *a = (NcgArena *)malloc(sizeof(NcgArena));
    if (!a) abort();
    a->block_size = block_size ? block_size : (64 * 1024);
    a->head = arena_block_new(a->block_size);
    a->total = 0;
    return a;
}

void ncg_arena_destroy(void *arena) {
    NcgArena *a = (NcgArena *)arena;
    if (!a) return;
    NcgArenaBlock *b = a->head;
    while (b) {
        NcgArenaBlock *n = b->next;
        free(b);
        b = n;
    }
    free(a);
}

void *ncg_arena_alloc(void *arena, size_t n) {
    NcgArena *a = (NcgArena *)arena;
    if (!a) return NULL;
    n = (n + 7u) & ~7u;
    if (a->head->used + n > a->head->cap) {
        size_t cap = n > a->block_size ? n : a->block_size;
        NcgArenaBlock *b = arena_block_new(cap);
        b->next = a->head;
        a->head = b;
    }
    void *p = a->head->data + a->head->used;
    a->head->used += n;
    a->total += n;
    return p;
}

char *ncg_arena_strdup(void *arena, const char *s) {
    if (!s) s = "";
    size_t n = strlen(s) + 1;
    char *p = (char *)ncg_arena_alloc(arena, n);
    memcpy(p, s, n);
    return p;
}
