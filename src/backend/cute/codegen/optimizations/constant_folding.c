//constant_folding.c
//fold MOV_RI chains and strength-reduce simple ALU on constants.
#include "../../include/cute/machine.h"
#include <string.h>
#include <stdint.h>

enum { CF_TRACK = 32 };

typedef struct {
    int used;
    NcgReg reg;
    int64_t val;
} CfEntry;

static CfEntry *find(CfEntry *t, int n, NcgReg r) {
    for (int i = 0; i < n; i++)
        if (t[i].used && t[i].reg == r) return &t[i];
    return NULL;
}

static void set(CfEntry *t, int n, NcgReg r, int64_t v) {
    CfEntry *e = find(t, n, r);
    if (e) { e->val = v; return; }
    for (int i = 0; i < n; i++) {
        if (!t[i].used) {
            t[i].used = 1;
            t[i].reg = r;
            t[i].val = v;
            return;
        }
    }
}

static void kill(CfEntry *t, int n, NcgReg r) {
    for (int i = 0; i < n; i++)
        if (t[i].used && t[i].reg == r) t[i].used = 0;
}

static void kill_all(CfEntry *t, int n) {
    for (int i = 0; i < n; i++) t[i].used = 0;
}

//preserve an operation when folding would overflow signed c arithmetic.
int ncg_constfold_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    CfEntry tab[CF_TRACK];
    memset(tab, 0, sizeof(tab));
    int w = 0;
    for (int i = 0; i < n; i++) {
        NcgInst in = insts[i];
        switch (in.op) {
            case NCG_OP_LABEL:
            case NCG_OP_JMP_REL:
            case NCG_OP_JE_REL: case NCG_OP_JNE_REL:
            case NCG_OP_JL_REL: case NCG_OP_JLE_REL:
            case NCG_OP_JG_REL: case NCG_OP_JGE_REL:
            case NCG_OP_CALL_REL: case NCG_OP_CALL_R:
            case NCG_OP_RET:
                kill_all(tab, CF_TRACK);
                insts[w++] = in;
                break;
            case NCG_OP_MOV_RI:
                set(tab, CF_TRACK, in.dst, in.imm);
                insts[w++] = in;
                break;
            case NCG_OP_MOV_RR: {
                CfEntry *s = find(tab, CF_TRACK, in.src);
                if (s) {
                    in.op = NCG_OP_MOV_RI;
                    in.imm = s->val;
                    in.src = 0;
                    set(tab, CF_TRACK, in.dst, s->val);
                } else {
                    kill(tab, CF_TRACK, in.dst);
                }
                insts[w++] = in;
                break;
            }
            case NCG_OP_ADD_RI: {
                CfEntry *e = find(tab, CF_TRACK, in.dst);
                int64_t value;
                if (e && !__builtin_add_overflow(e->val, in.imm, &value)) {
                    e->val = value;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = e->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_SUB_RI: {
                CfEntry *e = find(tab, CF_TRACK, in.dst);
                int64_t value;
                if (e && !__builtin_sub_overflow(e->val, in.imm, &value)) {
                    e->val = value;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = e->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_ADD_RR: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                CfEntry *s = find(tab, CF_TRACK, in.src);
                int64_t value;
                if (d && s && !__builtin_add_overflow(d->val, s->val, &value)) {
                    d->val = value;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                    in.src = 0;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_SUB_RR: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                CfEntry *s = find(tab, CF_TRACK, in.src);
                int64_t value;
                if (d && s && !__builtin_sub_overflow(d->val, s->val, &value)) {
                    d->val = value;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                    in.src = 0;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_IMUL_RR: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                CfEntry *s = find(tab, CF_TRACK, in.src);
                int64_t value;
                if (d && s && !__builtin_mul_overflow(d->val, s->val, &value)) {
                    d->val = value;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                    in.src = 0;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_AND_RR: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                CfEntry *s = find(tab, CF_TRACK, in.src);
                if (d && s) {
                    d->val &= s->val;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                    in.src = 0;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_OR_RR: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                CfEntry *s = find(tab, CF_TRACK, in.src);
                if (d && s) {
                    d->val |= s->val;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                    in.src = 0;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_XOR_RR: {
                if (in.dst == in.src) {
                    //xor r,r -> 0
                    set(tab, CF_TRACK, in.dst, 0);
                    in.op = NCG_OP_MOV_RI;
                    in.imm = 0;
                    in.src = 0;
                } else {
                    CfEntry *d = find(tab, CF_TRACK, in.dst);
                    CfEntry *s = find(tab, CF_TRACK, in.src);
                    if (d && s) {
                        d->val ^= s->val;
                        in.op = NCG_OP_MOV_RI;
                        in.imm = d->val;
                        in.src = 0;
                    } else kill(tab, CF_TRACK, in.dst);
                }
                insts[w++] = in;
                break;
            }
            case NCG_OP_NEG: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                if (d && d->val != INT64_MIN) {
                    d->val = -d->val;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_NOT: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                if (d) {
                    d->val = ~d->val;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_SHL_RI: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                if (d && in.imm >= 0 && in.imm < 64 && d->val >= 0 &&
                    d->val <= (INT64_MAX >> (int)in.imm)) {
                    d->val <<= (int)in.imm;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_SAR_RI: {
                CfEntry *d = find(tab, CF_TRACK, in.dst);
                if (d && in.imm >= 0 && in.imm < 64) {
                    d->val >>= (int)in.imm;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = d->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            default:
                //memory / unknown: drop tracking for safety
                if (in.op == NCG_OP_MOV_RM || in.op == NCG_OP_MOV_MR ||
                    in.op == NCG_OP_LEA || in.op == NCG_OP_IDIV)
                    kill_all(tab, CF_TRACK);
                else
                    kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
        }
    }
    return w;
}
