//dead_code.c
//
// Drop labels that nothing branches to and consecutive pure nops.
// Full DCE on SSA would need liveness; this is a conservative local pass.
//
#include "../../include/cute/machine.h"
#include <stdlib.h>
#include <string.h>

static int is_branch(NcgOpcode op) {
    switch (op) {
        case NCG_OP_JMP_REL:
        case NCG_OP_JE_REL: case NCG_OP_JZ_REL:
        case NCG_OP_JNE_REL: case NCG_OP_JNZ_REL:
        case NCG_OP_JL_REL: case NCG_OP_JLE_REL:
        case NCG_OP_JG_REL: case NCG_OP_JGE_REL:
        case NCG_OP_JB_REL: case NCG_OP_JBE_REL:
        case NCG_OP_JA_REL: case NCG_OP_JAE_REL:
        case NCG_OP_JP_REL: case NCG_OP_JNP_REL:
        case NCG_OP_CALL_REL:
            return 1;
        default:
            return 0;
    }
}

int ncg_dce_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    int max_lab = -1;
    for (int i = 0; i < n; i++) {
        if (insts[i].op == NCG_OP_LABEL && insts[i].label_id > max_lab)
            max_lab = insts[i].label_id;
        if (is_branch(insts[i].op) && insts[i].label_id > max_lab)
            max_lab = insts[i].label_id;
    }
    if (max_lab < 0) return n;
    int nlab = max_lab + 1;
    char *used = (char *)calloc((size_t)nlab, 1);
    if (!used) return n;
    for (int i = 0; i < n; i++) {
        if (is_branch(insts[i].op) && insts[i].label_id >= 0 &&
            insts[i].label_id < nlab)
            used[insts[i].label_id] = 1;
    }
    // entry and fall-through: keep label 0-ish always if present
    int w = 0;
    for (int i = 0; i < n; i++) {
        if (insts[i].op == NCG_OP_LABEL) {
            int id = insts[i].label_id;
            if (id >= 0 && id < nlab && !used[id]) {
                // keep if next is also label? drop unused
                continue;
            }
        }
        if (insts[i].op == NCG_OP_NONE || insts[i].op == NCG_OP_COMMENT)
            continue;
        insts[w++] = insts[i];
    }
    free(used);
    return w;
} 
