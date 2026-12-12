//vector.c
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct NcgVector {
    void *data;
    size_t len;
    size_t cap;
    size_t elem;
} NcgVector;

NcgVector *ncg_vec_create(size_t elem_size, size_t cap0) {
    NcgVector *v = (NcgVector *)calloc(1, sizeof(NcgVector));
    if (!v) return NULL;
    v->elem = elem_size ? elem_size : 1;
    v->cap = cap0 ? cap0 : 8;
    v->data = malloc(v->elem * v->cap);
    if (!v->data) { free(v); return NULL; }
    return v;
}

void ncg_vec_destroy(NcgVector *v) {
    if (!v) return;
    free(v->data);
    free(v);
}

static int ncg_vec_grow(NcgVector *v, size_t need) {
    if (v->cap >= need) return 0;
    size_t ncap = v->cap ? v->cap : 8;
    while (ncap < need) ncap *= 2;
    void *p = realloc(v->data, ncap * v->elem);
    if (!p) return -1;
    v->data = p;
    v->cap = ncap;
    return 0;
}

int ncg_vec_push(NcgVector *v, const void *elem) {
    if (!v || !elem) return -1;
    if (ncg_vec_grow(v, v->len + 1) != 0) return -1;
    memcpy((char *)v->data + v->len * v->elem, elem, v->elem);
    v->len++;
    return 0;
}

void *ncg_vec_at(NcgVector *v, size_t i) {
    if (!v || i >= v->len) return NULL;
    return (char *)v->data + i * v->elem;
}

size_t ncg_vec_len(const NcgVector *v) {
    return v ? v->len : 0;
}

void ncg_vec_clear(NcgVector *v) {
    if (v) v->len = 0;
}

int ncg_vec_pop(NcgVector *v, void *out) {
    if (!v || v->len == 0) return -1;
    v->len--;
    if (out)
        memcpy(out, (char *)v->data + v->len * v->elem, v->elem);
    return 0;
}
