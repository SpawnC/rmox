//expressions.c
//
// Emit helpers for common expression patterns as NcgInst sequences.
// Used by lower.c and tests; target roles via NcgTarget when needed.
//
#include "../../include/cute/machine.h"
#include "../../include/cute/target.h"
#include <string.h>

static int push(NcgInst *out, int *n, int cap, NcgInst i) {
    if (!out || !n || *n >= cap) return -1;
    out[(*n)++] = i;
    return 0;
}

static NcgReg t_ret(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret : NCG_REG_RAX;
}

static NcgReg t_s1(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_scratch1 : NCG_REG_RCX;
}

static NcgReg t_fp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_fp : NCG_REG_RBP;
}

void ncg_ex_mov_ri(NcgInst *out, int *n, int cap, NcgReg dst, int64_t imm) {
    push(out, n, cap, ncg_inst_mov_ri(dst, imm));
}

void ncg_ex_mov_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    if (dst == src) return;
    push(out, n, cap, ncg_inst_mov_rr(dst, src));
}

void ncg_ex_add_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    push(out, n, cap, ncg_inst_add_rr(dst, src));
}

void ncg_ex_sub_ri(NcgInst *out, int *n, int cap, NcgReg dst, int64_t imm) {
    push(out, n, cap, ncg_inst_sub_ri(dst, imm));
}

void ncg_ex_binop(NcgInst *out, int *n, int cap, NcgOpcode op, NcgReg dst, NcgReg src) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = op;
    i.dst = dst;
    i.src = src;
    i.size = 8;
    push(out, n, cap, i);
}

void ncg_ex_cmp_rr(NcgInst *out, int *n, int cap, NcgReg a, NcgReg b) {
    ncg_ex_binop(out, n, cap, NCG_OP_CMP_RR, a, b);
}

void ncg_ex_cmp_ri(NcgInst *out, int *n, int cap, NcgReg a, int64_t imm) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_CMP_RI;
    i.dst = a;
    i.imm = imm;
    push(out, n, cap, i);
}

void ncg_ex_neg(NcgInst *out, int *n, int cap, NcgReg r) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_NEG;
    i.dst = r;
    push(out, n, cap, i);
}

void ncg_ex_not(NcgInst *out, int *n, int cap, NcgReg r) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_NOT;
    i.dst = r;
    push(out, n, cap, i);
}

void ncg_ex_imul(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_IMUL_RR, dst, src);
}

void ncg_ex_and_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_AND_RR, dst, src);
}

void ncg_ex_or_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_OR_RR, dst, src);
}

void ncg_ex_xor_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_XOR_RR, dst, src);
}

void ncg_ex_test_rr(NcgInst *out, int *n, int cap, NcgReg a, NcgReg b) {
    ncg_ex_binop(out, n, cap, NCG_OP_TEST_RR, a, b);
}

void ncg_ex_add_ri(NcgInst *out, int *n, int cap, NcgReg dst, int64_t imm) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_ADD_RI;
    i.dst = dst;
    i.imm = imm;
    push(out, n, cap, i);
}

void ncg_ex_sub_rr(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg src) {
    ncg_ex_binop(out, n, cap, NCG_OP_SUB_RR, dst, src);
}

void ncg_ex_load(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg base, int32_t disp) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RM;
    i.dst = dst;
    i.base = base;
    i.disp = disp;
    i.size = 8;
    push(out, n, cap, i);
}

void ncg_ex_store(NcgInst *out, int *n, int cap, NcgReg src, NcgReg base, int32_t disp) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_MR;
    i.src = src;
    i.base = base;
    i.disp = disp;
    i.size = 8;
    push(out, n, cap, i);
}

void ncg_ex_lea(NcgInst *out, int *n, int cap, NcgReg dst, NcgReg base, int32_t disp) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_LEA;
    i.dst = dst;
    i.base = base;
    i.disp = disp;
    push(out, n, cap, i);
}

void ncg_ex_lea_rip(NcgInst *out, int *n, int cap, NcgReg dst, const char *sym) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_LEA_RIP;
    i.dst = dst;
    i.sym = (char *)sym;
    push(out, n, cap, i);
}

void ncg_ex_shl_ri(NcgInst *out, int *n, int cap, NcgReg dst, int sh) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_SHL_RI;
    i.dst = dst;
    i.imm = sh & 63;
    push(out, n, cap, i);
}

void ncg_ex_sar_ri(NcgInst *out, int *n, int cap, NcgReg dst, int sh) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_SAR_RI;
    i.dst = dst;
    i.imm = sh & 63;
    push(out, n, cap, i);
}

void ncg_ex_zero(NcgInst *out, int *n, int cap, NcgReg r) {
    ncg_ex_xor_rr(out, n, cap, r, r);
}

void ncg_ex_binop_into_ret(NcgInst *out, int *n, int cap, NcgOpcode op,
                           NcgReg left_src, NcgReg right_src) {
    NcgReg ret = t_ret();
    NcgReg s1 = t_s1();
    ncg_ex_mov_rr(out, n, cap, ret, left_src);
    ncg_ex_mov_rr(out, n, cap, s1, right_src);
    ncg_ex_binop(out, n, cap, op, ret, s1);
}

void ncg_ex_load_slot(NcgInst *out, int *n, int cap, NcgReg dst, int slot) {
    ncg_ex_load(out, n, cap, dst, t_fp(), -8 * (slot + 1));
}

void ncg_ex_store_slot(NcgInst *out, int *n, int cap, NcgReg src, int slot) {
    ncg_ex_store(out, n, cap, src, t_fp(), -8 * (slot + 1));
}

void ncg_ex_idiv(NcgInst *out, int *n, int cap, NcgReg divisor) {
    NcgInst cqo;
    memset(&cqo, 0, sizeof(cqo));
    cqo.op = NCG_OP_CQO;
    push(out, n, cap, cqo);
    NcgInst d;
    memset(&d, 0, sizeof(d));
    d.op = NCG_OP_IDIV;
    d.src = divisor;
    push(out, n, cap, d);
}

void ncg_ex_inc(NcgInst *out, int *n, int cap, NcgReg r) {
    ncg_ex_add_ri(out, n, cap, r, 1);
}

void ncg_ex_dec(NcgInst *out, int *n, int cap, NcgReg r) {
    ncg_ex_sub_ri(out, n, cap, r, 1);
}

void ncg_ex_memcpy_qword(NcgInst *out, int *n, int cap,
                         NcgReg dst_base, int32_t dst_disp,
                         NcgReg src_base, int32_t src_disp) {
    NcgReg s1 = t_s1();
    ncg_ex_load(out, n, cap, s1, src_base, src_disp);
    ncg_ex_store(out, n, cap, s1, dst_base, dst_disp);
}

void ncg_ex_push_reg(NcgInst *out, int *n, int cap, NcgReg r) {
    push(out, n, cap, ncg_inst_push(r));
}

void ncg_ex_pop_reg(NcgInst *out, int *n, int cap, NcgReg r) {
    push(out, n, cap, ncg_inst_pop(r));
}
