//calling_convention.c
//
// AAPCS64 call-frame layout helpers.
//
#include "../../../include/cute/target.h"

enum { NCG_A64_ARG_MAX = 8 };

int ncg_a64_stack_arg_offset(int arg_index) {
    // first stack arg above frame after saved FP/LR
    if (arg_index < NCG_A64_ARG_MAX) return -1;
    return 16 + (arg_index - NCG_A64_ARG_MAX) * 8;
}

int ncg_a64_caller_stack_adjust(int n_stack_args) {
    int bytes = n_stack_args * 8;
    if (bytes % 16) bytes += 8;
    return bytes;
}

int ncg_a64_local_offset(int slot) {
    // below FP: -8*(slot+1) after accounting for saved regs
    return -8 * (slot + 1);
}

int ncg_a64_frame_size(int n_locals, int n_callee_saves) {
    // save FP+LR = 16, plus locals and callee saves
    int bytes = 16 + 8 * (n_locals + n_callee_saves);
    if (bytes % 16) bytes = (bytes + 15) & ~15;
    return bytes;
}

int ncg_a64_is_reg_arg(int arg_index) {
    return arg_index >= 0 && arg_index < NCG_A64_ARG_MAX;
}

int ncg_a64_shadow_space(void) {
    return 0;
}
