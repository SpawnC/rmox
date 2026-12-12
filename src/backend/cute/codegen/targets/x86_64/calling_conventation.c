//calling_convention.c
#include "../../../include/cute/codegen.h"

enum { NCG_SYSV_ARG_MAX = 6 };

int ncg_sysv_stack_arg_offset(int arg_index) {
    if (arg_index < NCG_SYSV_ARG_MAX) return -1;
    return 8 + (arg_index - NCG_SYSV_ARG_MAX) * 8;
}

int ncg_sysv_shadow_space(void) {
    return 0;
}

int ncg_sysv_align_call_stack(int extra_pushes) {
    return (extra_pushes & 1) ? 8 : 0;
}

int ncg_sysv_arg_on_stack(int index) {
    return index >= NCG_SYSV_ARG_MAX;
}

int ncg_sysv_num_reg_args(int argc) {
    if (argc < 0) return 0;
    return argc > NCG_SYSV_ARG_MAX ? NCG_SYSV_ARG_MAX : argc;
}

int ncg_sysv_num_stack_args(int argc) {
    if (argc <= NCG_SYSV_ARG_MAX) return 0;
    return argc - NCG_SYSV_ARG_MAX;
}
