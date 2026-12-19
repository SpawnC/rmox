//abi.c
#include "../../../include/cute/target.h"

NcgReg ncg_a64_arg_reg(int index) {
    const NcgTarget *t = ncg_target_current();
    if (!t || index < 0 || index >= t->call_arg_regs) return t ? t->r_ret : (NcgReg)0;
    return t->r_arg[index];
}

int ncg_a64_arg_reg_count(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->call_arg_regs : 8;
}

NcgReg ncg_a64_return_reg(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret : (NcgReg)0;
}

NcgReg ncg_a64_return_reg_hi(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret_hi : (NcgReg)1;
}

int ncg_a64_is_fp_arg_reg(int index) {
    // v0..v7
    return index >= 0 && index < 8;
}
