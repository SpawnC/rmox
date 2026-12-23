//target.c
#include "../../include/cute/target.h"
#include <string.h>

int ncg_x86_encode(NcgBuf *b, const NcgInst *ins);

static const char *x86_reg_name(int phys) {
    static const char *names[] = {
        "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi",
        "r8","r9","r10","r11","r12","r13","r14","r15"
    };
    if (phys < 0 || phys >= 16) return "?";
    return names[phys];
}

void ncg_target_init_x86_64(NcgTarget *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->kind = NCG_TARGET_X86_64;
    out->ptr_size = 8;
    out->stack_align = 16;
    out->call_arg_regs = 6;
    out->phys_reg_count = 16;
    out->name = "x86_64";
    out->encode = ncg_x86_encode;
    out->reg_name = x86_reg_name;
    out->r_ret = NCG_REG_RAX;
    out->r_ret_hi = NCG_REG_RDX;
    out->r_scratch0 = NCG_REG_RAX;
    out->r_scratch1 = NCG_REG_RCX;
    out->r_fp = NCG_REG_RBP;
    out->r_sp = NCG_REG_RSP;
    out->r_arg[0] = NCG_REG_RDI;
    out->r_arg[1] = NCG_REG_RSI;
    out->r_arg[2] = NCG_REG_RDX;
    out->r_arg[3] = NCG_REG_RCX;
    out->r_arg[4] = NCG_REG_R8;
    out->r_arg[5] = NCG_REG_R9;
    // callee-saved preserved in prologue/epilogue
    out->r_callee[0] = NCG_REG_RBX;
    out->r_callee[1] = NCG_REG_R12;
    out->r_callee[2] = NCG_REG_R13;
    out->r_callee[3] = NCG_REG_R14;
    out->r_callee[4] = NCG_REG_R15;
    out->n_callee = 5;
    //
    // RA pool: callee-saved only. Survives print_int / calls.
    // Prologue save_mask already spills these when assigned.
    // Never put RAX/RCX/RDX/RSI/RDI/R8-R11 here.
    //
    out->r_ra_pool[0] = NCG_REG_RBX;
    out->r_ra_pool[1] = NCG_REG_R12;
    out->r_ra_pool[2] = NCG_REG_R13;
    out->r_ra_pool[3] = NCG_REG_R14;
    out->r_ra_pool[4] = NCG_REG_R15;
    out->n_ra_pool = 5;
}

void ncg_target_init_aarch64(NcgTarget *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->kind = NCG_TARGET_AARCH64;
    out->ptr_size = 8;
    out->stack_align = 16;
    out->call_arg_regs = 8;
    out->phys_reg_count = 32;
    out->name = "aarch64";
    out->encode = NULL;
    out->reg_name = NULL;
    out->r_ret = (NcgReg)0;       // x0
    out->r_ret_hi = (NcgReg)1;    // x1 (second return / mod scratch)
    // x9/x10: caller-saved temps, not overlapping args x0-x7
    out->r_scratch0 = (NcgReg)9;
    out->r_scratch1 = (NcgReg)10;
    out->r_fp = (NcgReg)29;
    out->r_sp = (NcgReg)31;
    for (int i = 0; i < 8; i++)
        out->r_arg[i] = (NcgReg)i;
    // callee-saved x19-x28
    for (int i = 0; i < 10; i++)
        out->r_callee[i] = (NcgReg)(19 + i);
    out->n_callee = 10;
    // RA pool: x19-x28 callee-saved (AAPCS64)
    for (int i = 0; i < 10; i++)
        out->r_ra_pool[i] = (NcgReg)(19 + i);
    out->n_ra_pool = 10;
}

const char *ncg_target_name(const NcgTarget *t) {
    if (!t) return "unknown";
    if (t->name) return t->name;
    return "unknown";
}

int ncg_target_is_x86_64(const NcgTarget *t) {
    return t && t->kind == NCG_TARGET_X86_64;
}

int ncg_target_is_aarch64(const NcgTarget *t) {
    return t && t->kind == NCG_TARGET_AARCH64;
}
