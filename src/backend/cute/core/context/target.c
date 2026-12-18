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
    //
    // Map through the same NcgReg index space for now: 0..15 ≈ x0..x15
    // until a dedicated AArch64 reg enum exists.
    //
    out->r_ret = (NcgReg)0;       // x0
    out->r_scratch0 = (NcgReg)0;
    out->r_scratch1 = (NcgReg)1;  // x1
    out->r_fp = (NcgReg)29;       // x29
    out->r_sp = (NcgReg)31;       // sp
    for (int i = 0; i < 8; i++)
        out->r_arg[i] = (NcgReg)i;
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
