//peephole.c

//
// Role: local instruction peephole on the native inst stream.
//
#include "../../include/cute/machine.h"
#include <string.h>

static int is_nop_mov(const NcgInst *a) {
    return a && a->op == NCG_OP_MOV_RR && a->dst == a->src;
}

int ncg_peep_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (is_nop_mov(&insts[i]))
            continue;
        //back-to-back mov ri to same dest: keep last
        if (w > 0 && insts[i].op == NCG_OP_MOV_RI && insts[w-1].op == NCG_OP_MOV_RI &&
            insts[i].dst == insts[w-1].dst) {
            insts[w-1] = insts[i];
            continue;
        }
        //mov rr a,b ; mov rr b,a  -> keep first only if no other use (local)
        if (w > 0 && insts[i].op == NCG_OP_MOV_RR && insts[w-1].op == NCG_OP_MOV_RR &&
            insts[i].dst == insts[w-1].src && insts[i].src == insts[w-1].dst) {
            continue;
        }
        //add/sub with zero
        if ((insts[i].op == NCG_OP_ADD_RI || insts[i].op == NCG_OP_SUB_RI) && insts[i].imm == 0)
            continue;
        //xor r,r already zeroing; skip following mov ri 0 to same r
        if (w > 0 && insts[w-1].op == NCG_OP_XOR_RR &&
            insts[w-1].dst == insts[w-1].src &&
            insts[i].op == NCG_OP_MOV_RI && insts[i].imm == 0 &&
            insts[i].dst == insts[w-1].dst)
            continue;
        insts[w++] = insts[i];
    }
    return w;
}
