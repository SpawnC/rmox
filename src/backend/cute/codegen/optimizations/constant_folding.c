//constant_folding.c

//
// Role: fold MOV imm + arithmetic where both operands are known.
//
#include "../../include/cute/machine.h"
#include <string.h>

int ncg_constfold_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    for (int i = 0; i + 1 < n; i++) {
        if (insts[i].op != NCG_OP_MOV_RI) continue;
        NcgReg r = insts[i].dst;
        int64_t v = insts[i].imm;
        if (insts[i+1].dst != r) continue;
        if (insts[i+1].op == NCG_OP_ADD_RI) {
            insts[i].imm = v + insts[i+1].imm;
            insts[i+1].op = NCG_OP_NONE;
        } else if (insts[i+1].op == NCG_OP_SUB_RI) {
            insts[i].imm = v - insts[i+1].imm;
            insts[i+1].op = NCG_OP_NONE;
        } else if (insts[i+1].op == NCG_OP_SHL_RI) {
            insts[i].imm = v << (insts[i+1].imm & 63);
            insts[i+1].op = NCG_OP_NONE;
        } else if (insts[i+1].op == NCG_OP_SAR_RI) {
            insts[i].imm = v >> (insts[i+1].imm & 63);
            insts[i+1].op = NCG_OP_NONE;
        }
    }
    //mov ri a,c1; mov ri b,c2; add rr a,b -> mov ri a, c1+c2 when b dies
    for (int i = 0; i + 2 < n; i++) {
        if (insts[i].op != NCG_OP_MOV_RI || insts[i+1].op != NCG_OP_MOV_RI) continue;
        if (insts[i+2].op != NCG_OP_ADD_RR) continue;
        if (insts[i+2].dst != insts[i].dst || insts[i+2].src != insts[i+1].dst) continue;
        insts[i].imm = insts[i].imm + insts[i+1].imm;
        insts[i+1].op = NCG_OP_NONE;
        insts[i+2].op = NCG_OP_NONE;
    }
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (insts[i].op == NCG_OP_NONE || insts[i].op == NCG_OP_COMMENT)
            continue;
        insts[w++] = insts[i];
    }
    return w;
}
