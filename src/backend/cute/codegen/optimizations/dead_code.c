//dead_code.c
#include "../../include/cute/machine.h"
#include <string.h>
#include <stdlib.h>

//drop mov to reg that is overwritten before any use (simple 1-pass)
int ncg_dce_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    char *dead = (char *)calloc((size_t)n, 1);
    if (!dead) return n;
    for (int i = 0; i < n; i++) {
        if (insts[i].op != NCG_OP_MOV_RI && insts[i].op != NCG_OP_MOV_RR)
            continue;
        NcgReg r = insts[i].dst;
        int used = 0;
        for (int j = i + 1; j < n; j++) {
            if (insts[j].op == NCG_OP_LABEL || insts[j].op == NCG_OP_JMP_REL ||
                insts[j].op == NCG_OP_JZ_REL || insts[j].op == NCG_OP_JNZ_REL ||
                insts[j].op == NCG_OP_JE_REL || insts[j].op == NCG_OP_JNE_REL ||
                insts[j].op == NCG_OP_CALL_REL || insts[j].op == NCG_OP_RET)
                break;
            if (insts[j].src == r || insts[j].base == r ||
                (insts[j].op != NCG_OP_MOV_RI && insts[j].op != NCG_OP_MOV_RR && insts[j].dst == r)) {
                used = 1;
                break;
            }
            if ((insts[j].op == NCG_OP_MOV_RI || insts[j].op == NCG_OP_MOV_RR) && insts[j].dst == r) {
                //overwritten without use
                break;
            }
        }
        if (!used) {
            //check overwrite exists
            int over = 0;
            for (int j = i + 1; j < n; j++) {
                if (insts[j].op == NCG_OP_LABEL) break;
                if ((insts[j].op == NCG_OP_MOV_RI || insts[j].op == NCG_OP_MOV_RR) && insts[j].dst == r) {
                    over = 1; break;
                }
                if (insts[j].src == r || insts[j].base == r) { over = 0; break; }
            }
            if (over) dead[i] = 1;
        }
    }
    int w = 0;
    for (int i = 0; i < n; i++)
        if (!dead[i]) insts[w++] = insts[i];
    free(dead);
    return w;
}
