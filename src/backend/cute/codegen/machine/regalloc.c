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
#include <stdint.h>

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

//args are emitted as IR_ARG before the call, but they are read at the call itself
int ncg_ir_call_args(const IrFunc *fn, int idx, int *arg_v) {
    int argc = (int)fn->insts[idx].imm;
    int n = 0;
    for (int z = 0; z < NCG_MAX_CALL_ARGS; z++) arg_v[z] = -1;
    for (int j = idx - 1; j >= 0; j--) {
        const IrInst *p = &fn->insts[j];
        if (p->op == IR_CALL || p->op == IR_CALL_INDIRECT) break;
        if (p->op != IR_ARG) continue;
        int k = (int)p->imm;
        if (k < 0 || k >= NCG_MAX_CALL_ARGS) continue;
        if (k + 1 > n) n = k + 1;
        if (arg_v[k] < 0) arg_v[k] = p->a;
    }
    if (argc > 0 && argc <= NCG_MAX_CALL_ARGS) n = argc;
    return n;
}

//registers read and written by one ir instruction
static void ir_use_def(const IrFunc *fn, int idx, int *uses, int *n_uses, int *def) {
    const IrInst *in = &fn->insts[idx];
    *n_uses = 0;
    *def = -1;
    switch (in->op) {
        case IR_NOP: case IR_LABEL: case IR_JMP: case IR_ARG:
            break;
        case IR_IMM: case IR_FIMM: case IR_LEA_STR: case IR_LEA_FUNC: case IR_LEA_LOCAL:
            *def = in->dst;
            break;
        case IR_COPY: case IR_NEG: case IR_NOT: case IR_BNOT: case IR_FNEG:
        case IR_I2F: case IR_F2I: case IR_LOAD:
            uses[(*n_uses)++] = in->a;
            *def = in->dst;
            break;
        case IR_STORE:
            uses[(*n_uses)++] = in->a;
            uses[(*n_uses)++] = in->b;
            break;
        case IR_JZ: case IR_JNZ: case IR_YIELD:
            uses[(*n_uses)++] = in->a;
            break;
        case IR_RET:
            uses[(*n_uses)++] = in->a;
            if (in->imm >= 2) uses[(*n_uses)++] = in->b;
            break;
        case IR_CALL: case IR_CALL_INDIRECT:
            *n_uses = ncg_ir_call_args(fn, idx, uses);
            if (in->op == IR_CALL_INDIRECT) uses[(*n_uses)++] = in->a;
            *def = in->dst;
            break;
        case IR_COMMENT:
            if (in->name && strcmp(in->name, "__store_sret") == 0)
                uses[(*n_uses)++] = in->a;
            else
                *def = in->dst;
            break;
        default:
            uses[(*n_uses)++] = in->a;
            uses[(*n_uses)++] = in->b;
            *def = in->dst;
            break;
    }
}

static int bit_get(const uint64_t *s, int v) { return (int)((s[v >> 6] >> (v & 63)) & 1u); }
static void bit_set(uint64_t *s, int v) { s[v >> 6] |= (uint64_t)1 << (v & 63); }
static void bit_clear(uint64_t *s, int v) { s[v >> 6] &= ~((uint64_t)1 << (v & 63)); }

//
//backward dataflow over the ir control flow graph, so that values carried
//around a loop back edge stay live for the whole loop.
//fills first/last with the hull of positions where each vreg is live.
//
static int compute_ranges(const IrFunc *fn, int nv, int *first, int *last) {
    int n = fn->inst_count;
    int words = (nv + 63) / 64;
    int max_lab = 0;
    for (int i = 0; i < n; i++)
        if (fn->insts[i].op == IR_LABEL && fn->insts[i].imm >= max_lab)
            max_lab = (int)fn->insts[i].imm + 1;
    int *lab_at = (int *)malloc(sizeof(int) * (size_t)(max_lab + 1));
    uint64_t *live = (uint64_t *)calloc((size_t)(n + 1) * (size_t)words, sizeof(uint64_t));
    uint64_t *cur = (uint64_t *)calloc((size_t)words, sizeof(uint64_t));
    if (!lab_at || !live || !cur) {
        free(lab_at); free(live); free(cur);
        return -1;
    }
    for (int i = 0; i <= max_lab; i++) lab_at[i] = n;
    for (int i = 0; i < n; i++)
        if (fn->insts[i].op == IR_LABEL && fn->insts[i].imm >= 0)
            lab_at[fn->insts[i].imm] = i;

    int uses[NCG_MAX_CALL_ARGS + 4];
    int n_uses, def;
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int i = n - 1; i >= 0; i--) {
            const IrInst *in = &fn->insts[i];
            memset(cur, 0, sizeof(uint64_t) * (size_t)words);
            if (in->op != IR_JMP && in->op != IR_RET)
                for (int w = 0; w < words; w++)
                    cur[w] |= live[(size_t)(i + 1) * (size_t)words + (size_t)w];
            if (in->op == IR_JMP || in->op == IR_JZ || in->op == IR_JNZ) {
                int t = (in->imm >= 0 && in->imm < max_lab) ? lab_at[in->imm] : n;
                for (int w = 0; w < words; w++)
                    cur[w] |= live[(size_t)t * (size_t)words + (size_t)w];
            }
            ir_use_def(fn, i, uses, &n_uses, &def);
            if (def >= 0 && def < nv) bit_clear(cur, def);
            for (int k = 0; k < n_uses; k++)
                if (uses[k] >= 0 && uses[k] < nv) bit_set(cur, uses[k]);
            uint64_t *slot = live + (size_t)i * (size_t)words;
            if (memcmp(slot, cur, sizeof(uint64_t) * (size_t)words) != 0) {
                memcpy(slot, cur, sizeof(uint64_t) * (size_t)words);
                changed = 1;
            }
        }
    }

    for (int p = 0; p < fn->n_params && p < nv; p++) {
        first[p] = 0;
        last[p] = 0;
    }
    for (int i = 0; i < n; i++) {
        ir_use_def(fn, i, uses, &n_uses, &def);
        const uint64_t *slot = live + (size_t)i * (size_t)words;
        for (int v = 0; v < nv; v++) {
            if (v != def && !bit_get(slot, v)) continue;
            if (first[v] < 0) first[v] = i;
            last[v] = i;
        }
    }
    free(lab_at); free(live); free(cur);
    return 0;
}

//
//some vregs must stay in memory: arrays are indexed through the frame, and
//an address of a local escapes with unknown extent. returns 0 when the whole
//function has to stay on the stack.
//
static int mark_pinned(const IrFunc *fn, int nv, char *pinned) {
    //gc scans only the stack, generators save vregs by index
    if (fn->is_gc || fn->is_gen) return 0;
    for (int i = 0; i < fn->inst_count; i++) {
        const IrInst *in = &fn->insts[i];
        int base = (int)in->imm, len = 0;
        if (in->op == IR_LEA_LOCAL) return 0;
        if (in->op == IR_COMMENT && in->name && in->name[0] == '!') return 0;
        if (in->op == IR_LOAD && in->b > 0) len = in->b;
        if (in->op == IR_STORE && !(in->name && strcmp(in->name, "ptr") == 0)) {
            len = in->name ? atoi(in->name) : 0;
            if (len <= 0) return 0;
        }
        for (int k = 0; k < len; k++)
            if (base - k >= 0 && base - k < nv) pinned[base - k] = 1;
    }
    return 1;
}

static int cmp_start(const void *a, const void *b) {
    const NcgLiveInterval *x = (const NcgLiveInterval *)a;
    const NcgLiveInterval *y = (const NcgLiveInterval *)b;
    if (x->start != y->start) return x->start - y->start;
    // shorter first when starts equal — better chance to fit in scarce pool
    int lx = x->end - x->start;
    int ly = y->end - y->start;
    if (lx != ly) return lx - ly;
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
    char *pinned = (char *)calloc((size_t)nv, 1);
    if (!first || !last || !pinned) {
        free(first); free(last); free(pinned);
        return -1;
    }
    for (int v = 0; v < nv; v++) { first[v] = -1; last[v] = -1; }
    if (!mark_pinned(fn, nv, pinned)) n_pool = 0;
    if (compute_ranges(fn, nv, first, last) != 0) {
        free(first); free(last); free(pinned);
        return -1;
    }

    // build interval array for live vregs only
    int n_iv = 0;
    for (int v = 0; v < nv; v++)
        if (first[v] >= 0 && !pinned[v]) n_iv++;
    out->intervals = (NcgLiveInterval *)calloc((size_t)(n_iv > 0 ? n_iv : 1), sizeof(NcgLiveInterval));
    out->n_intervals = n_iv;
    int k = 0;
    for (int v = 0; v < nv; v++) {
        if (first[v] < 0 || pinned[v]) {
            out->vreg_map[v] = -2 - v;
            continue;
        }
        NcgLiveInterval *iv = &out->intervals[k++];
        iv->vreg = v;
        iv->start = first[v];
        iv->end = last[v] >= first[v] ? last[v] : first[v];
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
    free(pinned);
    return 0;
}

int ncg_regalloc_for_target(const IrFunc *fn, NcgRegAllocResult *out) {
    const NcgTarget *t = ncg_target_current();
    if (!t || t->n_ra_pool <= 0) {
        // no pool - all spill
        return ncg_regalloc_run(fn, NULL, 0, out);
    }
    return ncg_regalloc_run(fn, t->r_ra_pool, t->n_ra_pool, out);
}
