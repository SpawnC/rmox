//calling_convention.c
//
// SysV call-frame layout helpers.
//
#include "../../../include/cute/codegen.h"

enum { NCG_SYSV_ARG_MAX = 6 };

int ncg_sysv_stack_arg_offset(int arg_index) {
    // after return address at [rbp+8], first stack arg at [rbp+16]
    if (arg_index < NCG_SYSV_ARG_MAX) return -1;
    return 16 + (arg_index - NCG_SYSV_ARG_MAX) * 8;
}

int ncg_sysv_shadow_space(void) {
    // Windows x64 uses 32; SysV does not
    return 0;
}

int ncg_sysv_caller_stack_adjust(int n_stack_args) {
    int bytes = n_stack_args * 8;
    // keep 16-byte alignment before call (ret addr will make it aligned)
    if (bytes % 16) bytes += 8;
    return bytes;
}

int ncg_sysv_local_offset(int slot) {
    // slot 0 -> [rbp-8]
    return -8 * (slot + 1);
}

int ncg_sysv_frame_size(int n_locals, int n_callee_saves) {
    int bytes = 8 * (n_locals + n_callee_saves);
    if (bytes % 16) bytes = (bytes + 15) & ~15;
    return bytes;
}

int ncg_sysv_is_reg_arg(int arg_index) {
    return arg_index >= 0 && arg_index < NCG_SYSV_ARG_MAX;
}
