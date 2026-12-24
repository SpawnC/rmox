//peephole.c
//
//local rewrites on the NcgInst stream before encode.
//
#include "../../include/cute/machine.h"

static int is_noop(const NcgInst *a) {
    if (a->op == NCG_OP_MOV_RR) return a->dst == a->src;
    if (a->op == NCG_OP_ADD_RI || a->op == NCG_OP_SUB_RI) return a->imm == 0;
    return 0;
}

int ncg_peep_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    int w = 0;
    for (int i = 0; i < n; i++) {
        NcgInst cur = insts[i];
        if (is_noop(&cur)) continue;
        //jump to the next instruction
        if (cur.op == NCG_OP_JMP_REL && i + 1 < n &&
            insts[i + 1].op == NCG_OP_LABEL && insts[i + 1].label_id == cur.label_id)
            continue;
        //mov a,b after mov a,b or mov b,a changes nothing
        if (cur.op == NCG_OP_MOV_RR && w > 0 && insts[w - 1].op == NCG_OP_MOV_RR) {
            const NcgInst *p = &insts[w - 1];
            if ((p->dst == cur.dst && p->src == cur.src) ||
                (p->dst == cur.src && p->src == cur.dst))
                continue;
        }
        insts[w++] = cur;
    }
    return w;
}
