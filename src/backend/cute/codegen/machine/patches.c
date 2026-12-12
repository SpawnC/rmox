//patches.c
#include <stdlib.h>
#include <stdio.h>
#include "../../include/cute/machine.h"

void ncg_patches_init(NcgPatchList *p) {
    if (!p) return;
    p->items = NULL;
    p->count = 0;
    p->cap = 0;
}

void ncg_patches_free(NcgPatchList *p) {
    if (!p) return;
    free(p->items);
    p->items = NULL;
    p->count = p->cap = 0;
}

void ncg_patches_add(NcgPatchList *p, size_t at, int label_id, size_t from) {
    if (!p) return;
    if (p->count >= p->cap) {
        int ncap = p->cap ? p->cap * 2 : 32;
        NcgPatch *n = (NcgPatch *)realloc(p->items, sizeof(NcgPatch) * (size_t)ncap);
        if (!n) abort();
        p->items = n;
        p->cap = ncap;
    }
    p->items[p->count].at = at;
    p->items[p->count].label_id = label_id;
    p->items[p->count].from = from;
    p->count++;
}

int ncg_patches_apply(NcgBuf *b, NcgPatchList *p, const size_t *label_offs, int nlabels) {
    if (!b || !p || !label_offs) return -1;
    for (int i = 0; i < p->count; i++) {
        NcgPatch *pt = &p->items[i];
        if (pt->label_id < 0 || pt->label_id >= nlabels) return -1;
        size_t target = label_offs[pt->label_id];
        int32_t rel = (int32_t)((int64_t)target - (int64_t)pt->from);
        if (pt->at + 4 > b->len) return -1;
        b->data[pt->at + 0] = (uint8_t)(rel);
        b->data[pt->at + 1] = (uint8_t)(rel >> 8);
        b->data[pt->at + 2] = (uint8_t)(rel >> 16);
        b->data[pt->at + 3] = (uint8_t)(rel >> 24);
    }
    return 0;
}

void ncg_ext_init(NcgExtList *e) {
    if (!e) return;
    e->items = NULL;
    e->count = 0;
    e->cap = 0;
}

void ncg_ext_free(NcgExtList *e) {
    if (!e) return;
    for (int i = 0; i < e->count; i++) free(e->items[i].sym);
    free(e->items);
    e->items = NULL;
    e->count = e->cap = 0;
}

void ncg_ext_add(NcgExtList *e, size_t at, size_t from, const char *sym) {
    if (!e || !sym) return;
    if (e->count >= e->cap) {
        int ncap = e->cap ? e->cap * 2 : 16;
        NcgExtReloc *n = (NcgExtReloc *)realloc(e->items, sizeof(NcgExtReloc) * (size_t)ncap);
        if (!n) abort();
        e->items = n;
        e->cap = ncap;
    }
    e->items[e->count].at = at;
    e->items[e->count].from = from;
    e->items[e->count].sym = ncg_strdup(sym);
    e->count++;
}
