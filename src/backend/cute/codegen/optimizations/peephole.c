//peephole.c
//
// Local instruction rewrites on NcgInst streams before encode.
//
#include "../../include/cute/machine.h"
#include <string.h>

static int is_nop_mov(const NcgInst *a) {
    return a->op == NCG_OP_MOV_RR && a->dst == a->src;
}

static int is_add_zero(const NcgInst *a) {
    return a->op == NCG_OP_ADD_RI && a->imm == 0;
}

static int is_sub_zero(const NcgInst *a) {
    return a->op == NCG_OP_SUB_RI && a->imm == 0;
}

static int is_imul_one(const NcgInst *a) {
    return 0; // imul-rr has no imm form here
}

//
// mov r, r  /  add r, 0  /  sub r, 0  -> delete
// mov a, b; mov b, a  (no side uses) -> keep first only if second is pure swap noise
//
int ncg_peep_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    int w = 0;
    for (int i = 0; i < n; i++) {
        NcgInst *cur = &insts[i];
        if (is_nop_mov(cur) || is_add_zero(cur) || is_sub_zero(cur))
            continue;
        //
        // mov r, imm0; xor r,r style: leave (encode may prefer xor later)
        //
        if (i + 1 < n) {
            NcgInst *nxt = &insts[i + 1];
            // mov a,b ; mov a,b  -> one mov
            if (cur->op == NCG_OP_MOV_RR && nxt->op == NCG_OP_MOV_RR &&
                cur->dst == nxt->dst && cur->src == nxt->src) {
                continue;
            }
            // mov a,b ; mov b,a -> mov a,b (when a!=b)
            if (cur->op == NCG_OP_MOV_RR && nxt->op == NCG_OP_MOV_RR &&
                cur->dst == nxt->src && cur->src == nxt->dst &&
                cur->dst != cur->src) {
                insts[w++] = *cur;
                i++;
                continue;
            }
            // jmp L; label L -> label L
            if (cur->op == NCG_OP_JMP_REL && nxt->op == NCG_OP_LABEL &&
                cur->label_id == nxt->label_id) {
                continue;
            }
        }
        insts[w++] = *cur;
    }
    //
    // Second pass: fold mov r, imm; add r, imm2 -> mov r, imm+imm2
    //
    int w2 = 0;
    for (int i = 0; i < w; i++) {
        if (i + 1 < w &&
            insts[i].op == NCG_OP_MOV_RI &&
            insts[i + 1].op == NCG_OP_ADD_RI &&
            insts[i].dst == insts[i + 1].dst) {
            NcgInst m = insts[i];
            m.imm = insts[i].imm + insts[i + 1].imm;
            insts[w2++] = m;
            i++;
            continue;
        }
        if (i + 1 < w &&
            insts[i].op == NCG_OP_MOV_RI &&
            insts[i + 1].op == NCG_OP_SUB_RI &&
            insts[i].dst == insts[i + 1].dst) {
            NcgInst m = insts[i];
            m.imm = insts[i].imm - insts[i + 1].imm;
            insts[w2++] = m;
            i++;
            continue;
        }
        // mov r, r  -> drop
        if (insts[i].op == NCG_OP_MOV_RR && insts[i].dst == insts[i].src)
            continue;
        // add r, 0 / sub r, 0 -> drop
        if ((insts[i].op == NCG_OP_ADD_RI || insts[i].op == NCG_OP_SUB_RI) &&
            insts[i].imm == 0)
            continue;
        // xor r,r already is zeroing - leave it
        // jmp L; label L -> drop jmp
        if (insts[i].op == NCG_OP_JMP_REL && i + 1 < n &&
            insts[i + 1].op == NCG_OP_LABEL &&
            insts[i].label_id == insts[i + 1].label_id) {
            continue;
        }
        // mov r, imm0; add r, imm1 -> mov r, imm0+imm1
        if (i + 1 < n &&
            insts[i].op == NCG_OP_MOV_RI &&
            insts[i + 1].op == NCG_OP_ADD_RI &&
            insts[i].dst == insts[i + 1].dst) {
            NcgInst m = insts[i];
            m.imm = insts[i].imm + insts[i + 1].imm;
            insts[w2++] = m;
            i++;
            continue;
        }
        // mov r, imm; imul r, r2 when imm==1 -> just keep r (drop imul if dst==r)
        if (i + 1 < n &&
            insts[i].op == NCG_OP_MOV_RI &&
            insts[i].imm == 1 &&
            insts[i + 1].op == NCG_OP_IMUL_RR &&
            insts[i + 1].dst == insts[i].dst) {
            // imul dst, src with dst already 1 is rare; skip fold
        }
        insts[w2++] = insts[i];
    }
    (void)is_imul_one;
    return w2;
}
