//addressing.c
#include "../../include/cute/machine.h"
#include <string.h>

void ncg_mem_base(NcgInst *ins, NcgReg base, int32_t disp) {
    if (!ins) return;
    ins->base = base;
    ins->disp = disp;
}

void ncg_mem_rsi(NcgInst *ins, NcgReg base, NcgReg index, int scale, int32_t disp) {
    if (!ins) return;
    ins->base = base;
    ins->src = index;
    ins->disp = disp;
    (void)scale;
}

int ncg_disp_is_imm8(int32_t disp) {
    return disp >= -128 && disp <= 127;
}

int ncg_needs_sib(NcgReg base) {
    return ncg_reg_code(base) == NCG_REG_RSP || base == NCG_REG_R12;
}

//emit lea dst, [base+disp]
NcgInst ncg_inst_lea_bd(NcgReg dst, NcgReg base, int32_t disp) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_LEA;
    i.dst = dst;
    i.base = base;
    i.disp = disp;
    return i;
}

//emit mov dst, [base+disp]
NcgInst ncg_inst_load64(NcgReg dst, NcgReg base, int32_t disp) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RM;
    i.dst = dst;
    i.base = base;
    i.disp = disp;
    i.size = 8;
    return i;
}

//emit mov [base+disp], src
NcgInst ncg_inst_store64(NcgReg base, int32_t disp, NcgReg src) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_MR;
    i.src = src;
    i.base = base;
    i.disp = disp;
    i.size = 8;
    return i;
}
