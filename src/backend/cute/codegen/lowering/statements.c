//statements.c
#include "../../include/cute/machine.h"
#include <string.h>

void ncg_st_ret_reg(NcgInst *out, int *n, int cap, NcgReg val) {
    if (!out || !n || *n >= cap) return;
    if (val != NCG_REG_RAX)
        out[(*n)++] = ncg_inst_mov_rr(NCG_REG_RAX, val);
    out[(*n)++] = ncg_inst_ret();
}

void ncg_st_ret_imm(NcgInst *out, int *n, int cap, int64_t imm) {
    if (!out || !n || *n >= cap) return;
    out[(*n)++] = ncg_inst_mov_ri(NCG_REG_RAX, imm);
    out[(*n)++] = ncg_inst_ret();
}

void ncg_st_prologue(NcgInst *out, int *n, int cap, int frame_bytes) {
    if (!out || !n || *n + 3 > cap) return;
    out[(*n)++] = ncg_inst_push(NCG_REG_RBP);
    out[(*n)++] = ncg_inst_mov_rr(NCG_REG_RBP, NCG_REG_RSP);
    if (frame_bytes > 0)
        out[(*n)++] = ncg_inst_sub_ri(NCG_REG_RSP, frame_bytes);
}

void ncg_st_epilogue(NcgInst *out, int *n, int cap) {
    if (!out || !n || *n + 2 > cap) return;
    out[(*n)++] = ncg_inst_mov_rr(NCG_REG_RSP, NCG_REG_RBP);
    out[(*n)++] = ncg_inst_pop(NCG_REG_RBP);
}

//store callee-saved reg to [rbp - 8*(slot+1)]
void ncg_st_save_reg(NcgInst *out, int *n, int cap, NcgReg r, int slot) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_MR;
    i.src = r;
    i.base = NCG_REG_RBP;
    i.disp = -8 * (slot + 1);
    out[(*n)++] = i;
}

void ncg_st_restore_reg(NcgInst *out, int *n, int cap, NcgReg r, int slot) {
    if (!out || !n || *n >= cap) return;
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RM;
    i.dst = r;
    i.base = NCG_REG_RBP;
    i.disp = -8 * (slot + 1);
    out[(*n)++] = i;
}
