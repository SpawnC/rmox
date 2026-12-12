//expressions.c
#include "../../include/cute/machine.h"
#include <string.h>

void ncg_ex_mov_ri(NcgInst *out, int *n, int cap, NcgReg dst, int64_t imm) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_mov_ri(dst, imm);
}

void ncg_ex_mov_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_mov_rr(dst, src);
}

void ncg_ex_add_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_add_rr(dst, src);
}

void ncg_ex_sub_ri(NcgInst *out, int *n, int cap, NcgReg dst, int64_t imm) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_sub_ri(dst, imm);
}

void ncg_ex_binop(NcgInst *out, int *n, int cap, NcgOpcode op, NcgReg dst, NcgReg src) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = op;
    i.dst = dst;
    i.src = src;
    out[(*n)++] = i;
}

void ncg_ex_cmp_rr(NcgInst *out, int *n, int cap, NcgReg a, NcgReg b) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_CMP_RR;
    i.dst = a;
    i.src = b;
    out[(*n)++] = i;
}

void ncg_ex_neg(NcgInst *out, int *n, int cap, NcgReg r) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_NEG;
    i.dst = r;
    out[(*n)++] = i;
}

void ncg_ex_imul(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_IMUL_RR, dst, src);
}
