//calling_convention.c
#include "../../../include/cute/target.h"

enum { NCG_A64_ARG_MAX = 8 };

int ncg_a64_stack_arg_offset(int arg_index) {
    // AAPCS64: stack args at [sp+0] after regs
    if (arg_index < NCG_A64_ARG_MAX) return -1;
    return (arg_index - NCG_A64_ARG_MAX) * 8;
}

int ncg_a64_shadow_space(void) {
    return 0;
}

int ncg_a64_align_call_stack(int extra_slots) {
    // keep 16-byte SP alignment
    return (extra_slots & 1) ? 8 : 0;
}

int ncg_a64_arg_on_stack(int index) {
    return index >= NCG_A64_ARG_MAX;
}

int ncg_a64_num_reg_args(int argc) {
    if (argc < 0) return 0;
    return argc > NCG_A64_ARG_MAX ? NCG_A64_ARG_MAX : argc;
}

int ncg_a64_num_stack_args(int argc) {
    if (argc <= NCG_A64_ARG_MAX) return 0;
    return argc - NCG_A64_ARG_MAX;
}
