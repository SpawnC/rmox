//abi.c
//
// AAPCS64 integer/pointer ABI helpers for the aarch64 target.
//
#include "../../../include/cute/target.h"

int ncg_a64_abi_ptr_size(void) { return 8; }

int ncg_a64_abi_stack_align(void) { return 16; }

int ncg_a64_abi_call_arg_regs(void) {
    return 8; // x0-x7
}

int ncg_a64_abi_ret_reg(void) { return 0; }

int ncg_a64_abi_ret_hi_reg(void) { return 1; }

//
// Stack arg slot for 0-based arg index (after the 8 register args).
// Offset from FP after standard prologue (saved fp at [fp], lr at [fp+8]):
// first stack arg at [fp+16].
//
int ncg_a64_abi_stack_arg_off(int arg_index) {
    if (arg_index < 8) return -1;
    return 16 + (arg_index - 8) * 8;
}

//
// Red zone: AAPCS64 does not define an x86-style red zone for leafs
// in the same way; treat as 0 so frames are always explicit.
//
int ncg_a64_abi_red_zone(void) { return 0; }

int ncg_a64_abi_is_var_frame_needed(int n_locals, int n_stack_args) {
    (void)n_stack_args;
    return n_locals > 0;
}
