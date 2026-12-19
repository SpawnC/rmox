//regalloc.c
//
// Linear-scan register allocator for the native backend.
//
// Algorithm (Poletto & Sarkar style, simplified):
//   1. Compute live intervals [start,end] per vreg from IR order.
//   2. Sort intervals by start.
//   3. Maintain active list sorted by end.
//   4. Expire ends before current start; free their phys regs.
//   5. If free phys available, assign; else spill the active
//      interval with the furthest end (or current if longer).
//
// Stack homes always exist at [fp-8*(v+1)]. Phys assignment is
// an optimization; spills stay correct for arrays.
//
#include "../../include/cute/regalloc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

void ncg_ra_result_init(NcgRegAllocResult *r) {
    if (!r) return;
    memset(r, 0, sizeof(*r));
}

void ncg_ra_result_free(NcgRegAllocResult *r) {
    if (!r) return;
    free(r->vreg_map);
    free(r->intervals);
    memset(r, 0, sizeof(*r));
}

static int max_i(int a, int b) { return a > b ? a : b; }
static int min_i(int a, int b) { return a < b ? a : b; }

static void touch_vreg(int *first, int *last, int *uses, int nv, int v, int pos) {
    if (v < 0 || v >= nv) return;
    if (first[v] < 0) first[v] = pos;
    last[v] = pos;
    uses[v]++;
}

static int cmp_start(const void *a, const void *b) {
    const NcgLiveInterval *x = (const NcgLiveInterval *)a;
    const NcgLiveInterval *y = (const NcgLiveInterval *)b;
    if (x->start != y->start) return x->start - y->start;
    return x->vreg - y->vreg;
}

//
// Active set: intervals currently covering `pos`, sorted by end ascending.
//
typedef struct {
    NcgLiveInterval **items;
    int count;
    int cap;
} ActiveSet;

static void active_init(ActiveSet *a) {
    memset(a, 0, sizeof(*a));
}

static void active_free(ActiveSet *a) {
    free(a->items);
    memset(a, 0, sizeof(*a));
}

static void active_push(ActiveSet *a, NcgLiveInterval *iv) {
    if (a->count >= a->cap) {
        int ncap = a->cap ? a->cap * 2 : 16;
        NcgLiveInterval **n = (NcgLiveInterval **)realloc(a->items, sizeof(*n) * (size_t)ncap);
        if (!n) abort();
        a->items = n;
        a->cap = ncap;
    }
    // insert sorted by end
    int i = a->count;
    while (i > 0 && a->items[i - 1]->end > iv->end) {
        a->items[i] = a->items[i - 1];
        i--;
    }
    a->items[i] = iv;
    a->count++;
}

static void active_remove_at(ActiveSet *a, int idx) {
    for (int i = idx; i < a->count - 1; i++)
        a->items[i] = a->items[i + 1];
    a->count--;
}

// Expire intervals that ended before `pos`.
static void expire_old(ActiveSet *a, int pos, int *free_regs, int *n_free, int n_pool) {
    (void)n_pool;
    int i = 0;
    while (i < a->count) {
        NcgLiveInterval *iv = a->items[i];
        if (iv->end >= pos) break;
        if (iv->assigned >= 0 && !iv->spilled) {
            free_regs[(*n_free)++] = iv->assigned;
        }
        active_remove_at(a, i);
    }
}

static int take_free(int *free_regs, int *n_free) {
    if (*n_free <= 0) return -1;
    return free_regs[--(*n_free)];
}

// Spill: pick active with latest end; if current ends later, spill current.
static void spill_one(ActiveSet *a, NcgLiveInterval *cur, int *free_regs, int *n_free) {
    if (a->count == 0) {
        cur->spilled = 1;
        cur->assigned = -1;
        return;
    }
    // furthest end is last in sorted-by-end list
    NcgLiveInterval *victim = a->items[a->count - 1];
    if (victim->end > cur->end) {
        // spill victim, take its reg
        cur->assigned = victim->assigned;
        cur->spilled = 0;
        victim->spilled = 1;
        victim->assigned = -1;
        active_remove_at(a, a->count - 1);
        active_push(a, cur);
    } else {
        cur->spilled = 1;
        cur->assigned = -1;
    }
    (void)free_regs;
    (void)n_free;
}

int ncg_regalloc_run(const IrFunc *fn, const NcgReg *pool, int n_pool, NcgRegAllocResult *out) {
    if (!fn || !out) return -1;
    ncg_ra_result_init(out);
    if (n_pool < 1 || !pool) n_pool = 0;

    int nv = fn->n_vregs > 0 ? fn->n_vregs : 1;
    for (int i = 0; i < fn->inst_count; i++) {
        const IrInst *in = &fn->insts[i];
        int ids[4] = { in->dst, in->a, in->b, (int)in->imm };
        for (int k = 0; k < 3; k++)
            if (ids[k] + 1 > nv) nv = ids[k] + 1;
        if ((in->op == IR_LOAD || in->op == IR_STORE) && (int)in->imm + 1 > nv)
            nv = (int)in->imm + 1;
    }
    if (nv < 1) nv = 1;
    out->n_vregs = nv;
    out->vreg_map = (int *)calloc((size_t)nv, sizeof(int));
    if (!out->vreg_map) return -1;

    int *first = (int *)malloc((size_t)nv * sizeof(int));
    int *last  = (int *)malloc((size_t)nv * sizeof(int));
    int *uses  = (int *)calloc((size_t)nv, sizeof(int));
    if (!first || !last || !uses) {
        free(first); free(last); free(uses);
        return -1;
    }
    for (int v = 0; v < nv; v++) { first[v] = -1; last[v] = -1; }

    //
    // Linear pass: record first/last use. Params are live from pos 0.
    //
    for (int p = 0; p < fn->n_params && p < nv; p++) {
        first[p] = 0;
        last[p] = 0;
        uses[p]++;
    }
    for (int i = 0; i < fn->inst_count; i++) {
        const IrInst *in = &fn->insts[i];
        // uses before def
        touch_vreg(first, last, uses, nv, in->a, i);
        touch_vreg(first, last, uses, nv, in->b, i);
        if (in->op == IR_LOAD || in->op == IR_STORE)
            touch_vreg(first, last, uses, nv, (int)in->imm, i);
        if (in->dst >= 0)
            touch_vreg(first, last, uses, nv, in->dst, i);
    }
    // extend param last to at least first real use
    for (int p = 0; p < fn->n_params && p < nv; p++) {
        if (last[p] < first[p]) last[p] = first[p];
    }

    // build interval array for live vregs only
    int n_iv = 0;
    for (int v = 0; v < nv; v++)
        if (first[v] >= 0) n_iv++;
    out->intervals = (NcgLiveInterval *)calloc((size_t)(n_iv > 0 ? n_iv : 1), sizeof(NcgLiveInterval));
    out->n_intervals = n_iv;
    int k = 0;
    for (int v = 0; v < nv; v++) {
        if (first[v] < 0) {
            out->vreg_map[v] = -2 - v; // unused -> spill home
            continue;
        }
        NcgLiveInterval *iv = &out->intervals[k++];
        iv->vreg = v;
        iv->start = first[v];
        iv->end = last[v] >= first[v] ? last[v] : first[v];
        iv->uses = uses[v];
        iv->assigned = -1;
        iv->spilled = 0;
    }

    qsort(out->intervals, (size_t)n_iv, sizeof(NcgLiveInterval), cmp_start);

    int *free_regs = (int *)malloc((size_t)(n_pool > 0 ? n_pool : 1) * sizeof(int));
    int n_free = 0;
    for (int i = 0; i < n_pool; i++)
        free_regs[n_free++] = (int)pool[i];

    ActiveSet active;
    active_init(&active);

    for (int i = 0; i < n_iv; i++) {
        NcgLiveInterval *iv = &out->intervals[i];
        expire_old(&active, iv->start, free_regs, &n_free, n_pool);
        int phys = take_free(free_regs, &n_free);
        if (phys >= 0) {
            iv->assigned = phys;
            iv->spilled = 0;
            active_push(&active, iv);
        } else if (n_pool > 0) {
            spill_one(&active, iv, free_regs, &n_free);
        } else {
            iv->spilled = 1;
            iv->assigned = -1;
        }
    }

    // write vreg_map
    out->spill_count = 0;
    out->assigned_count = 0;
    for (int i = 0; i < n_iv; i++) {
        NcgLiveInterval *iv = &out->intervals[i];
        if (iv->spilled || iv->assigned < 0) {
            out->vreg_map[iv->vreg] = -2 - iv->vreg;
            out->spill_count++;
        } else {
            out->vreg_map[iv->vreg] = iv->assigned;
            out->assigned_count++;
        }
    }
    // unused already set

    active_free(&active);
    free(free_regs);
    free(first);
    free(last);
    free(uses);
    return 0;
}

int ncg_regalloc_for_target(const IrFunc *fn, NcgRegAllocResult *out) {
    const NcgTarget *t = ncg_target_current();
    if (!t || t->n_ra_pool <= 0) {
        // no pool — all spill
        return ncg_regalloc_run(fn, NULL, 0, out);
    }
    return ncg_regalloc_run(fn, t->r_ra_pool, t->n_ra_pool, out);
}
