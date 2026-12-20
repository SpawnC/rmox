//abi.c
//
// AAPCS64 (ARM64 Procedure Call Standard) helpers.
//
#include "../../../include/cute/target.h"

NcgReg ncg_a64_arg_reg(int index) {
    const NcgTarget *t = ncg_target_current();
    if (t && index >= 0 && index < t->call_arg_regs)
        return t->r_arg[index];
    if (index < 0 || index >= 8) return (NcgReg)0;
    return (NcgReg)index;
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

int ncg_a64_ptr_size(void) { return 8; }

int ncg_a64_stack_align(void) { return 16; }

int ncg_a64_max_reg_args(void) { return 8; }

int ncg_a64_max_fp_reg_args(void) { return 8; } // v0-v7

int ncg_a64_red_zone(void) {
    // no red zone on AAPCS64 Linux
    return 0;
}

int ncg_a64_is_integer_class(int size) {
    return size > 0 && size <= 16;
}
