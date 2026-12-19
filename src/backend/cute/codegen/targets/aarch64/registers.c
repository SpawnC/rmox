//registers.c
#include "../../../include/cute/machine.h"
#include "../../../include/cute/target.h"

int ncg_a64_ptr_bits(void) { return 64; }

int ncg_a64_phys(NcgReg r) {
    int v = (int)r;
    if (v == (int)NCG_REG_RSP || v == 31) return 31;
    if (v == (int)NCG_REG_RBP || v == 29) return 29;
    if (v >= 0 && v <= 30) return v;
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

NcgReg ncg_a64_scratch2(void) {
    return (NcgReg)2;
}
