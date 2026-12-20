//statements.c
//
// Prologue / epilogue / return / call / if-while helpers.
// Uses NcgTarget roles so the same sequences work for x86_64 and aarch64.
//
#include "../../include/cute/machine.h"
#include "../../include/cute/target.h"
#include <string.h>

static int push(NcgInst *out, int *n, int cap, NcgInst i) {
    if (!out || !n || *n >= cap) return -1;
    out[(*n)++] = i;
    return 0;
}

static NcgReg fp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_fp : NCG_REG_RBP;
}

static NcgReg sp(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_sp : NCG_REG_RSP;
}

static NcgReg retreg(void) {
    const NcgTarget *t = ncg_target_current();
    return t ? t->r_ret : NCG_REG_RAX;
}

void ncg_st_ret_reg(NcgInst *out, int *n, int cap, NcgReg val) {
    NcgReg r = retreg();
    if (val != r)
        push(out, n, cap, ncg_inst_mov_rr(r, val));
    push(out, n, cap, ncg_inst_ret());
}

void ncg_st_ret_imm(NcgInst *out, int *n, int cap, int64_t imm) {
    push(out, n, cap, ncg_inst_mov_ri(retreg(), imm));
    push(out, n, cap, ncg_inst_ret());
}

void ncg_st_prologue(NcgInst *out, int *n, int cap, int frame_bytes) {
    push(out, n, cap, ncg_inst_push(fp()));
    push(out, n, cap, ncg_inst_mov_rr(fp(), sp()));
    if (frame_bytes > 0) {
        int64_t b = frame_bytes;
        if (b % 16) b = (b + 15) & ~15;
        push(out, n, cap, ncg_inst_sub_ri(sp(), b));
    }
}

void ncg_st_epilogue(NcgInst *out, int *n, int cap) {
    push(out, n, cap, ncg_inst_mov_rr(sp(), fp()));
    push(out, n, cap, ncg_inst_pop(fp()));
    push(out, n, cap, ncg_inst_ret());
}

void ncg_st_call_sym(NcgInst *out, int *n, int cap, const char *sym) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_CALL_REL;
    i.sym = (char *)sym;
    i.label_id = -1;
    push(out, n, cap, i);
}

void ncg_st_call_reg(NcgInst *out, int *n, int cap, NcgReg fn) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_CALL_R;
    i.dst = fn;
    push(out, n, cap, i);
}

void ncg_st_save_callee(NcgInst *out, int *n, int cap, int mask) {
    const NcgTarget *t = ncg_target_current();
    if (!t) return;
    int slot = 0;
    for (int ci = 0; ci < t->n_callee && ci < 12; ci++) {
        if (!(mask & (1 << ci))) continue;
        NcgInst st;
        memset(&st, 0, sizeof(st));
        st.op = NCG_OP_MOV_MR;
        st.src = t->r_callee[ci];
        st.base = fp();
        st.disp = -8 * (slot + 1);
        push(out, n, cap, st);
        slot++;
    }
}

void ncg_st_restore_callee(NcgInst *out, int *n, int cap, int mask) {
    const NcgTarget *t = ncg_target_current();
    if (!t) return;
    int slot = 0;
    for (int ci = 0; ci < t->n_callee && ci < 12; ci++) {
        if (!(mask & (1 << ci))) continue;
        NcgInst ld;
        memset(&ld, 0, sizeof(ld));
        ld.op = NCG_OP_MOV_RM;
        ld.dst = t->r_callee[ci];
        ld.base = fp();
        ld.disp = -8 * (slot + 1);
        push(out, n, cap, ld);
        slot++;
    }
}

void ncg_st_arg(NcgInst *out, int *n, int cap, int i, NcgReg src) {
    const NcgTarget *t = ncg_target_current();
    if (!t || i < 0 || i >= t->call_arg_regs) return;
    NcgReg dst = t->r_arg[i];
    if (src != dst)
        push(out, n, cap, ncg_inst_mov_rr(dst, src));
}

void ncg_st_arg_imm(NcgInst *out, int *n, int cap, int i, int64_t imm) {
    const NcgTarget *t = ncg_target_current();
    if (!t || i < 0 || i >= t->call_arg_regs) return;
    push(out, n, cap, ncg_inst_mov_ri(t->r_arg[i], imm));
}

void ncg_st_if_false(NcgInst *out, int *n, int cap, NcgReg cond, int lab_false) {
    NcgInst t;
    memset(&t, 0, sizeof(t));
    t.op = NCG_OP_TEST_RR;
    t.dst = cond;
    t.src = cond;
    push(out, n, cap, t);
    NcgInst j;
    memset(&j, 0, sizeof(j));
    j.op = NCG_OP_JZ_REL;
    j.label_id = lab_false;
    push(out, n, cap, j);
}

void ncg_st_if_true(NcgInst *out, int *n, int cap, NcgReg cond, int lab_true) {
    NcgInst t;
    memset(&t, 0, sizeof(t));
    t.op = NCG_OP_TEST_RR;
    t.dst = cond;
    t.src = cond;
    push(out, n, cap, t);
    NcgInst j;
    memset(&j, 0, sizeof(j));
    j.op = NCG_OP_JNZ_REL;
    j.label_id = lab_true;
    push(out, n, cap, j);
}

void ncg_st_jmp(NcgInst *out, int *n, int cap, int lab) {
    NcgInst j;
    memset(&j, 0, sizeof(j));
    j.op = NCG_OP_JMP_REL;
    j.label_id = lab;
    push(out, n, cap, j);
}

void ncg_st_label(NcgInst *out, int *n, int cap, int lab) {
    push(out, n, cap, ncg_inst_label(lab));
}

void ncg_st_while_begin(NcgInst *out, int *n, int cap, int lab_cond) {
    ncg_st_label(out, n, cap, lab_cond);
}

void ncg_st_while_cond_end(NcgInst *out, int *n, int cap, NcgReg cond, int lab_end) {
    ncg_st_if_false(out, n, cap, cond, lab_end);
}

void ncg_st_while_end(NcgInst *out, int *n, int cap, int lab_cond, int lab_end) {
    ncg_st_jmp(out, n, cap, lab_cond);
    ncg_st_label(out, n, cap, lab_end);
}

void ncg_st_comment(NcgInst *out, int *n, int cap, const char *text) {
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_COMMENT;
    i.sym = (char *)text;
    push(out, n, cap, i);
}

int ncg_st_align_frame(int bytes) {
    if (bytes < 0) bytes = 0;
    if (bytes % 16) bytes = (bytes + 15) & ~15;
    return bytes;
}
