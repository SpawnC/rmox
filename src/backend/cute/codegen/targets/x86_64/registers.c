//registers.c
#include "../../../include/cute/machine.h"
#include "../../../include/cute/target.h"

int ncg_x64_reg_encoding(NcgReg r) {
    return ncg_reg_code(r);
}

int ncg_x64_reg_needs_rex(NcgReg r) {
    return ncg_reg_is_extended(r);
}

NcgReg ncg_x64_scratch0(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_scratch0 : NCG_REG_RAX;
}

NcgReg ncg_x64_scratch1(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_scratch1 : NCG_REG_RCX;
}

NcgReg ncg_x64_scratch2(void) {
    return NCG_REG_RDX;
}

NcgReg ncg_x64_fp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_fp : NCG_REG_RBP;
}

NcgReg ncg_x64_sp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_sp : NCG_REG_RSP;
}

int ncg_x64_is_callee_saved(NcgReg r) {
    return r == NCG_REG_RBX || r == NCG_REG_RBP ||
           r == NCG_REG_R12 || r == NCG_REG_R13 ||
           r == NCG_REG_R14 || r == NCG_REG_R15;
}

int ncg_x64_is_caller_saved(NcgReg r) {
    return !ncg_x64_is_callee_saved(r) && r != NCG_REG_RSP;
}

int ncg_x64_is_arg_reg(NcgReg r) {
    return r == NCG_REG_RDI || r == NCG_REG_RSI || r == NCG_REG_RDX ||
           r == NCG_REG_RCX || r == NCG_REG_R8  || r == NCG_REG_R9;
}

int ncg_x64_arg_index(NcgReg r) {
    if (r == NCG_REG_RDI) return 0;
    if (r == NCG_REG_RSI) return 1;
    if (r == NCG_REG_RDX) return 2;
    if (r == NCG_REG_RCX) return 3;
    if (r == NCG_REG_R8)  return 4;
    if (r == NCG_REG_R9)  return 5;
    return -1;
}

const char *ncg_x64_reg_name(NcgReg r) {
    return ncg_reg_name(r);
}

const char *ncg_x64_reg_name_32(NcgReg r) {
    static const char *n32[] = {
        "eax","ecx","edx","ebx","esp","ebp","esi","edi",
        "r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d"
    };
    int c = ncg_reg_code(r);
    if (c < 0 || c > 15) return "?";
    return n32[c];
}

int ncg_x64_phys_count(void) { return 16; }
