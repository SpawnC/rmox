//abi.c
#include "../../../include/cute/codegen.h"

NcgReg ncg_sysv_arg_reg(int index) {
    static const NcgReg regs[6] = {
        NCG_REG_RDI, NCG_REG_RSI, NCG_REG_RDX,
        NCG_REG_RCX, NCG_REG_R8, NCG_REG_R9
    };
    if (index < 0 || index >= 6) return NCG_REG_RAX;
    return regs[index];
}

int ncg_sysv_arg_reg_count(void) {
    return 6;
}

NcgReg ncg_sysv_return_reg(void) {
    return NCG_REG_RAX;
}

NcgReg ncg_sysv_return_reg_hi(void) {
    return NCG_REG_RDX;
}

int ncg_sysv_is_fp_arg_reg(int index) {
    //xmm0..xmm7 for float args; not modeled as NcgReg yet
    return index >= 0 && index < 8;
}
