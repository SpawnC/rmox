//dead_code.c

//
// Role: remove dead MOV that are overwritten before any use.
// CALL is a barrier; argument registers into a call are live.
//
#include "../../include/cute/machine.h"
#include <string.h>
#include <stdlib.h>

static int is_call(NcgOpcode op) {
    return op == NCG_OP_CALL_REL;
}

static int inst_reads_reg(const NcgInst *in, NcgReg r) {
    if (!in) return 0;
    if (is_call(in->op)) {
        //SysV argument registers may be live into the call
        if (r == NCG_REG_RDI || r == NCG_REG_RSI || r == NCG_REG_RDX ||
            r == NCG_REG_RCX || r == NCG_REG_R8 || r == NCG_REG_R9)
            return 1;
        //caller-saved still may be used by callee but we only protect args
        return 0;
    }
    if (in->src == r || in->base == r) return 1;
    //shifts use rcx as count
    if ((in->op == NCG_OP_SHL_RC || in->op == NCG_OP_SAR_RC) && r == NCG_REG_RCX)
        return 1;
    //idiv uses rax/rdx implicitly
    if (in->op == NCG_OP_IDIV && (r == NCG_REG_RAX || r == NCG_REG_RDX || r == NCG_REG_RCX))
        return 1;
    if (in->op == NCG_OP_CQO && (r == NCG_REG_RAX || r == NCG_REG_RDX))
        return 1;
    return 0;
}

static int is_barrier(NcgOpcode op) {
    switch (op) {
        case NCG_OP_LABEL:
        case NCG_OP_JMP_REL:
        case NCG_OP_JZ_REL:
        case NCG_OP_JNZ_REL:
        case NCG_OP_JE_REL:
        case NCG_OP_JNE_REL:
        case NCG_OP_JL_REL:
        case NCG_OP_JLE_REL:
        case NCG_OP_JG_REL:
        case NCG_OP_JGE_REL:
        case NCG_OP_CALL_REL:
        case NCG_OP_RET:
            return 1;
        default:
            return 0;
    }
}

int ncg_dce_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    char *dead = (char *)calloc((size_t)n, 1);
    if (!dead) return n;

    for (int i = 0; i < n; i++) {
        if (insts[i].op != NCG_OP_MOV_RI && insts[i].op != NCG_OP_MOV_RR)
            continue;
        NcgReg r = insts[i].dst;
        int used = 0;
        int over = 0;
        for (int j = i + 1; j < n; j++) {
            if (is_barrier(insts[j].op) && !is_call(insts[j].op))
                break;
            if (inst_reads_reg(&insts[j], r)) {
                used = 1;
                break;
            }
            if (is_call(insts[j].op)) {
                //
                // Call is a full barrier for DCE of argument setup.
                // Anything moved into an arg reg before the call is live.
                //
                if (inst_reads_reg(&insts[j], r))
                    used = 1;
                break;
            }
            if ((insts[j].op == NCG_OP_MOV_RI || insts[j].op == NCG_OP_MOV_RR) &&
                insts[j].dst == r) {
                over = 1;
                break;
            }
        }
        if (!used && over) dead[i] = 1;
    }

    int w = 0;
    for (int i = 0; i < n; i++)
        if (!dead[i]) insts[w++] = insts[i];
    free(dead);
    return w;
}
