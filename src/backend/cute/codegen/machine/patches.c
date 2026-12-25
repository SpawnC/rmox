//patches.c
// expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include <stdlib.h>
#include <stdio.h>
#include "../../include/cute/machine.h"
#include "../../include/cute/target.h"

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
    int is_a64 = ncg_target_is_aarch64(ncg_target_current());
    for (int i = 0; i < p->count; i++) {
        NcgPatch *pt = &p->items[i];
        if (pt->label_id < 0 || pt->label_id >= nlabels) return -1;
        size_t target = label_offs[pt->label_id];
        if (target == (size_t)-1) return -1; //branch to a label that was never placed
        if (is_a64) {
            //
            // AArch64: patch the 32-bit insn at `at`.
            // B: imm26 = (target - at) / 4
            // B.cond: imm19 in bits 23:5
            //
            if (pt->at + 4 > b->len) return -1;
            uint32_t insn = (uint32_t)b->data[pt->at] |
                ((uint32_t)b->data[pt->at + 1] << 8) |
                ((uint32_t)b->data[pt->at + 2] << 16) |
                ((uint32_t)b->data[pt->at + 3] << 24);
            int64_t off = (int64_t)target - (int64_t)pt->at;
            if (off & 3) return -1;
            int64_t imm = off >> 2;
            if ((insn & 0xFC000000u) == 0x14000000u ||
                (insn & 0xFC000000u) == 0x94000000u) {
                // B or BL
                if (imm < -(1 << 25) || imm >= (1 << 25)) return -1;
                insn = (insn & 0xFC000000u) | ((uint32_t)imm & 0x03FFFFFFu);
            } else if ((insn & 0xFF000010u) == 0x54000000u) {
                // B.cond
                if (imm < -(1 << 18) || imm >= (1 << 18)) return -1;
                insn = (insn & 0xFF00001Fu) | (((uint32_t)imm & 0x7FFFFu) << 5);
            } else {
                return -1;
            }
            b->data[pt->at + 0] = (uint8_t)(insn);
            b->data[pt->at + 1] = (uint8_t)(insn >> 8);
            b->data[pt->at + 2] = (uint8_t)(insn >> 16);
            b->data[pt->at + 3] = (uint8_t)(insn >> 24);
        } else {
            int32_t rel = (int32_t)((int64_t)target - (int64_t)pt->from);
            if (pt->at + 4 > b->len) return -1;
            b->data[pt->at + 0] = (uint8_t)(rel);
            b->data[pt->at + 1] = (uint8_t)(rel >> 8);
            b->data[pt->at + 2] = (uint8_t)(rel >> 16);
            b->data[pt->at + 3] = (uint8_t)(rel >> 24);
        }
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

void ncg_ext_add_kind(NcgExtList *e, size_t at, size_t from, const char *sym, int kind) {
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
    e->items[e->count].kind = kind;
    e->count++;
}

void ncg_ext_add(NcgExtList *e, size_t at, size_t from, const char *sym) {
    ncg_ext_add_kind(e, at, from, sym, 0);
}
