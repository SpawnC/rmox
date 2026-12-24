//constant_folding.c
//
// Fold MOV_RI chains and strength-reduce simple ALU on constants.
//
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
                if (e) {
                    e->val += in.imm;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = e->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_SUB_RI: {
                CfEntry *e = find(tab, CF_TRACK, in.dst);
                if (e) {
                    e->val -= in.imm;
                    in.op = NCG_OP_MOV_RI;
                    in.imm = e->val;
                } else kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            }
            case NCG_OP_ADD_RR:
            case NCG_OP_SUB_RR:
            case NCG_OP_IMUL_RR:
            case NCG_OP_AND_RR:
            case NCG_OP_OR_RR:
            case NCG_OP_XOR_RR:
            case NCG_OP_NEG:
            case NCG_OP_NOT:
            case NCG_OP_SHL_RI:
            case NCG_OP_SAR_RI:
                kill(tab, CF_TRACK, in.dst);
                insts[w++] = in;
                break;
            default:
                // memory / unknown: drop tracking for safety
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
