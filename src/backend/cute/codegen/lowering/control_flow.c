//control_flow.c
#include "../../include/cute/machine.h"
#include <string.h>

void ncg_cf_label(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_label(id);
}

void ncg_cf_jmp(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_jmp(id);
}

void ncg_cf_jz(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_jz(id);
}

void ncg_cf_jnz(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_JNZ_REL;
    i.label_id = id;
    out[(*n)++] = i;
}

//branch if equal after cmp already done
void ncg_cf_je(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_JE_REL;
    i.label_id = id;
    out[(*n)++] = i;
}

void ncg_cf_jne(NcgInst *out, int *n, int cap, int id) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_JNE_REL;
    i.label_id = id;
    out[(*n)++] = i;
}

//test reg,reg ; jz label
void ncg_cf_branch_false(NcgInst *out, int *n, int cap, NcgReg reg, int label) {
    if (!out || !n || *n + 2 > cap) return;
    NcgInst t;
    memset(&t, 0, sizeof(t));
    t.op = NCG_OP_TEST_RR;
    t.dst = reg;
    t.src = reg;
    out[(*n)++] = t;
    out[(*n)++] = ncg_inst_jz(label);
}
