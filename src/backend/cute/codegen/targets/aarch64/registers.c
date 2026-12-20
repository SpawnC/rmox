//registers.c
#include "../../../include/cute/machine.h"
#include "../../../include/cute/target.h"

int ncg_a64_ptr_bits(void) { return 64; }

int ncg_a64_phys(NcgReg r) {
    int v = (int)r;
    if (v >= 0 && v <= 31) return v;
    return 0;
}

NcgReg ncg_a64_scratch0(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_scratch0 : (NcgReg)0;
}

NcgReg ncg_a64_scratch1(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_scratch1 : (NcgReg)1;
}

NcgReg ncg_a64_scratch2(void) { return (NcgReg)2; }

NcgReg ncg_a64_fp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_fp : (NcgReg)29;
}

NcgReg ncg_a64_sp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_sp : (NcgReg)31;
}

NcgReg ncg_a64_lr(void) { return (NcgReg)30; }

int ncg_a64_is_callee_saved(int phys) {
    // x19-x28
    return phys >= 19 && phys <= 28;
}

int ncg_a64_is_caller_saved(int phys) {
    return phys >= 0 && phys <= 18;
}

int ncg_a64_is_arg_reg(int phys) {
    return phys >= 0 && phys <= 7;
}

int ncg_a64_phys_count(void) { return 32; }

const char *ncg_a64_reg_name(int phys) {
    static const char *names[] = {
        "x0","x1","x2","x3","x4","x5","x6","x7",
        "x8","x9","x10","x11","x12","x13","x14","x15",
        "x16","x17","x18","x19","x20","x21","x22","x23",
        "x24","x25","x26","x27","x28","x29","x30","sp"
    };
    if (phys < 0 || phys >= 32) return "?";
    return names[phys];
}

const char *ncg_a64_reg_name_w(int phys) {
    static const char *names[] = {
        "w0","w1","w2","w3","w4","w5","w6","w7",
        "w8","w9","w10","w11","w12","w13","w14","w15",
        "w16","w17","w18","w19","w20","w21","w22","w23",
        "w24","w25","w26","w27","w28","w29","w30","wsp"
    };
    if (phys < 0 || phys >= 32) return "?";
    return names[phys];
}
