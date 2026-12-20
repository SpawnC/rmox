//abi.c
//
// System V AMD64 ABI helpers for the native backend.
//
#include "../../../include/cute/codegen.h"
#include "../../../include/cute/target.h"

NcgReg ncg_sysv_arg_reg(int index) {
    const NcgTarget *t = ncg_target_current();
    if (t && index >= 0 && index < t->call_arg_regs)
        return t->r_arg[index];
    static const NcgReg regs[6] = {
        NCG_REG_RDI, NCG_REG_RSI, NCG_REG_RDX,
        NCG_REG_RCX, NCG_REG_R8, NCG_REG_R9
    };
    if (index < 0 || index >= 6) return NCG_REG_RAX;
    return regs[index];
}

int ncg_sysv_arg_reg_count(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->call_arg_regs : 6;
}

NcgReg ncg_sysv_return_reg(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret : NCG_REG_RAX;
}

NcgReg ncg_sysv_return_reg_hi(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret_hi : NCG_REG_RDX;
}

// xmm0..xmm7 for float args
int ncg_sysv_is_fp_arg_reg(int index) {
    return index >= 0 && index < 8;
}

int ncg_sysv_red_zone(void) {
    return 128;
}

int ncg_sysv_ptr_size(void) {
    return 8;
}

int ncg_sysv_stack_align(void) {
    return 16;
}

int ncg_sysv_max_reg_args(void) {
    return 6;
}

int ncg_sysv_max_fp_reg_args(void) {
    return 8;
}

// size of a stack slot for integer/pointer args
int ncg_sysv_arg_slot_size(void) {
    return 8;
}

// true if class is INTEGER in SysV sense (int, ptr, bool)
int ncg_sysv_is_integer_class(int size) {
    return size > 0 && size <= 8;
}
