//calling_convention.c
//
// Map logical arg index -> physical register or stack for AAPCS64.
//
#include "../../../include/cute/target.h"
#include "../../../include/cute/machine.h"

NcgReg ncg_a64_cc_arg_reg(int i) {
    if (i < 0 || i > 7) return (NcgReg)0;
    return (NcgReg)i; // x0-x7
}

int ncg_a64_cc_arg_is_stack(int i) {
    return i >= 8;
}

int ncg_a64_cc_n_reg_args(void) { return 8; }

//
// Caller-saved (temp) set used across calls: x0-x18 except we treat
// x9-x15 as usable scratch. Callee must preserve x19-x28, fp, lr.
//
int ncg_a64_cc_clobbered_by_call(int phys) {
    if (phys < 0 || phys > 18) return 0;
    // x0-x18 caller-saved under AAPCS64
    return 1;
}

int ncg_a64_cc_must_save(int phys) {
    return phys >= 19 && phys <= 28;
}
