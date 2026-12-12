//instructions.c
#include "../../../include/cute/machine.h"
#include <string.h>

NcgInst ncg_x64_mov_rr(NcgReg dst, NcgReg src) {
    return ncg_inst_mov_rr(dst, src);
}

NcgInst ncg_x64_mov_ri(NcgReg dst, int64_t imm) {
    return ncg_inst_mov_ri(dst, imm);
}

NcgInst ncg_x64_add_rr(NcgReg dst, NcgReg src) {
    return ncg_inst_add_rr(dst, src);
}

NcgInst ncg_x64_sub_ri(NcgReg dst, int64_t imm) {
    return ncg_inst_sub_ri(dst, imm);
}

NcgInst ncg_x64_push(NcgReg r) {
    return ncg_inst_push(r);
}

NcgInst ncg_x64_pop(NcgReg r) {
    return ncg_inst_pop(r);
}

NcgInst ncg_x64_ret(void) {
    return ncg_inst_ret();
}

NcgInst ncg_x64_call_sym(const char *name) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_CALL_REL;
    i.sym = name;
    i.label_id = -1;
    return i;
}

NcgInst ncg_x64_jmp(int label) {
    return ncg_inst_jmp(label);
}

NcgInst ncg_x64_jz(int label) {
    return ncg_inst_jz(label);
}

NcgInst ncg_x64_nop_label(int id) {
    return ncg_inst_label(id);
}
