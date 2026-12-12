//registers.c
#include "../../../include/cute/machine.h"

//target-local aliases over machine register helpers
int ncg_x64_reg_encoding(NcgReg r) {
    return ncg_reg_code(r);
}

int ncg_x64_reg_needs_rex(NcgReg r) {
    return ncg_reg_is_extended(r);
}

NcgReg ncg_x64_scratch0(void) { return NCG_REG_RAX; }
NcgReg ncg_x64_scratch1(void) { return NCG_REG_RCX; }
NcgReg ncg_x64_scratch2(void) { return NCG_REG_RDX; }
