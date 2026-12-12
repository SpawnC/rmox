//instruction.c
#include <string.h>
#include "../../include/cute/machine.h"

NcgInst ncg_inst_ret(void) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_RET;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_mov_rr(NcgReg dst, NcgReg src) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RR;
    i.dst = dst;
    i.src = src;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_mov_ri(NcgReg dst, int64_t imm) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RI;
    i.dst = dst;
    i.imm = imm;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_add_rr(NcgReg dst, NcgReg src) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_ADD_RR;
    i.dst = dst;
    i.src = src;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_sub_ri(NcgReg dst, int64_t imm) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_SUB_RI;
    i.dst = dst;
    i.imm = imm;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_push(NcgReg r) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_PUSH;
    i.dst = r;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_pop(NcgReg r) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_POP;
    i.dst = r;
    i.size = 8;
    return i;
}

NcgInst ncg_inst_label(int id) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_LABEL;
    i.label_id = id;
    return i;
}

NcgInst ncg_inst_jmp(int label_id) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_JMP_REL;
    i.label_id = label_id;
    return i;
}

NcgInst ncg_inst_jz(int label_id) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_JZ_REL;
    i.label_id = label_id;
    return i;
}
