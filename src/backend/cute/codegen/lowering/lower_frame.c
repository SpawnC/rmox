//lower_frame.c
//vreg homes, spill, call setup, cmp/binop helpers, result buffer.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "lower_priv.h"

//target role registers - do not hard-code RAX/RBP in new code.
NcgReg tr_ret(void) { return ncg_target_current()->r_ret; }
NcgReg tr_s0(void) { return ncg_target_current()->r_scratch0; }
NcgReg tr_s1(void) { return ncg_target_current()->r_scratch1; }
NcgReg tr_fp(void) { return ncg_target_current()->r_fp; }
NcgReg tr_sp(void) { return ncg_target_current()->r_sp; }
NcgReg tr_arg(int i) {
    const NcgTarget *t = ncg_target_current();
    if (i < 0 || i >= t->call_arg_regs) return t->r_ret;
    return t->r_arg[i];
}
NcgReg tr_ret_hi(void) {
    return ncg_target_current()->r_ret_hi;
}
int tr_callee_n(void) {
    return ncg_target_current()->n_callee;
}
NcgReg tr_callee(int i) {
    const NcgTarget *t = ncg_target_current();
    if (i < 0 || i >= t->n_callee) return t->r_ret;
    return t->r_callee[i];
}


void ncg_lower_result_init(NcgLowerResult *r) {
    if (!r) return;
    memset(r, 0, sizeof(*r));
}

void ncg_lower_result_free(NcgLowerResult *r) {
    if (!r) return;
    free(r->insts);
    free(r->vreg_map);
    if (r->str_refs) {
        for (int i = 0; i < r->str_ref_count; i++) free(r->str_refs[i].bytes);
        free(r->str_refs);
    }
    memset(r, 0, sizeof(*r));
}

int ncg_lower_push(NcgLowerResult *r, NcgInst ins) {
    if (!r) return -1;
    if (r->inst_count >= r->inst_cap) {
        int ncap = r->inst_cap ? r->inst_cap * 2 : 64;
        NcgInst *n = (NcgInst *)realloc(r->insts, sizeof(NcgInst) * (size_t)ncap);
        if (!n) return -1;
        r->insts = n;
        r->inst_cap = ncap;
    }
    r->insts[r->inst_count++] = ins;
    return 0;
}


//vreg_map[v] >= 0 => phys reg, < -1 => spill slot index -(map+2)

char *ncg_unescape(const char *s) {
    if (!s) return ncg_strdup("");
    size_t n = strlen(s);
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    size_t w = 0;
    for (size_t i = 0; s[i]; i++) {
        if (s[i] == '\\' && s[i+1]) {
            char c = s[++i];
            if (c == 'n') out[w++] = '\n';
            else if (c == 't') out[w++] = '\t';
            else if (c == 'r') out[w++] = '\r';
            else if (c == '0') out[w++] = '\0';
            else if (c == '\\') out[w++] = '\\';
            else if (c == '"') out[w++] = '"';
            else if (c == '\'') out[w++] = '\'';
            else out[w++] = c;
        } else {
            out[w++] = s[i];
        }
    }
    out[w] = 0;
    return out;
}

//stack home for virtual register v:
//[rbp - 8*(v+1)]
//using the vreg id as the slot index keeps arrays contiguous.
int32_t vreg_home(int vreg) {
    return -8 * (vreg + 1);
}

int32_t spill_disp(NcgLowerResult *r, int spill_idx) {
    (void)r;
    //spill_idx is treated as a vreg id after regalloc rewrite below
    return vreg_home(spill_idx);
}

int vreg_is_reg(NcgLowerResult *r, int v) {
    return v >= 0 && v < r->n_vregs && r->vreg_map[v] >= 0;
}

NcgReg vreg_reg(NcgLowerResult *r, int v) {
    return (NcgReg)r->vreg_map[v];
}

int vreg_spill(NcgLowerResult *r, int v) {
    (void)r;
    //home is keyed by vreg id, not by spill order
    return v;
}

void emit_load_vreg(NcgLowerResult *r, NcgReg dest, int vreg) {
    if (vreg < 0) return;
    if (vreg_is_reg(r, vreg)) {
        NcgReg src = vreg_reg(r, vreg);
        if (src != dest)
            ncg_lower_push(r, ncg_inst_mov_rr(dest, src));
        return;
    }
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_RM;
    i.dst = dest;
    i.base = tr_fp();
    i.disp = spill_disp(r, vreg_spill(r, vreg));
    i.size = 8;
    ncg_lower_push(r, i);
}

void emit_store_vreg(NcgLowerResult *r, int vreg, NcgReg src) {
    if (vreg < 0) return;
    if (vreg_is_reg(r, vreg)) {
        NcgReg dst = vreg_reg(r, vreg);
        if (dst != src)
            ncg_lower_push(r, ncg_inst_mov_rr(dst, src));
        return;
    }
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = NCG_OP_MOV_MR;
    i.src = src;
    i.base = tr_fp();
    i.disp = spill_disp(r, vreg_spill(r, vreg));
    i.size = 8;
    ncg_lower_push(r, i);
}

//every vreg has a stack home. phys registers are assigned only with RMOX_RA=1.
int ncg_regalloc(NcgLowerResult *r, const IrFunc *fn) {
    NcgRegAllocResult ra;
    if (ncg_regalloc_for_target(fn, &ra) != 0) return -1;
    const char *e = getenv("RMOX_RA");
    r->n_vregs = ra.n_vregs;
    r->spill_count = ra.spill_count;
    r->vreg_map = ra.vreg_map;
    ra.vreg_map = NULL;
    if (!e || e[0] != '1') {
        for (int v = 0; v < r->n_vregs; v++)
            r->vreg_map[v] = -2 - v;
        r->spill_count = r->n_vregs;
    }
    ncg_ra_result_free(&ra);
    return 0;
}

//restore callee saves, drop the frame and return; the return regs are not touched
void emit_epilogue(NcgLowerResult *r) {
    int slot = r->frame_slots;
    for (int ci = 0; ci < tr_callee_n() && ci < 12; ci++) {
        if (!(r->callee_save_mask & (1 << ci))) continue;
        NcgInst ld;
        memset(&ld, 0, sizeof(ld));
        ld.op = NCG_OP_MOV_RM;
        ld.dst = tr_callee(ci);
        ld.base = tr_fp();
        ld.disp = -8 * (slot + 1);
        ncg_lower_push(r, ld);
        slot++;
    }
    ncg_lower_push(r, ncg_inst_mov_rr(tr_sp(), tr_fp()));
    ncg_lower_push(r, ncg_inst_pop(tr_fp()));
    ncg_lower_push(r, ncg_inst_ret());
}

//direct and indirect calls share argument setup.
//stack args go into one 16 aligned block, because aarch64 faults on any
//sp relative access while sp is misaligned.
void emit_call(NcgLowerResult *r, const IrFunc *fn, int idx) {
    const IrInst *in = &fn->insts[idx];
    int arg_v[NCG_MAX_CALL_ARGS];
    int arg_n = ncg_ir_call_args(fn, idx, arg_v);
    int nreg = ncg_target_current()->call_arg_regs;
    if (nreg > 8) nreg = 8;
    int stack_args = arg_n > nreg ? arg_n - nreg : 0;
    int block = (stack_args * 8 + 15) & ~15;
    if (block)
        ncg_lower_push(r, ncg_inst_sub_ri(tr_sp(), block));
    for (int ai = nreg; ai < arg_n; ai++) {
        emit_load_vreg(r, tr_ret(), arg_v[ai]);
        NcgInst st;
        memset(&st, 0, sizeof(st));
        st.op = NCG_OP_MOV_MR;
        st.src = tr_ret();
        st.base = tr_sp();
        st.disp = (ai - nreg) * 8;
        ncg_lower_push(r, st);
    }
    for (int ai = 0; ai < arg_n && ai < nreg; ai++)
        emit_load_vreg(r, tr_arg(ai), arg_v[ai]);
    NcgInst call;
    memset(&call, 0, sizeof(call));
    call.label_id = -1;
    if (in->op == IR_CALL_INDIRECT) {
        //scratch0 is never an argument register (x9 on aarch64, rax on x86)
        emit_load_vreg(r, tr_s0(), in->a);
        call.op = NCG_OP_CALL_R;
        call.dst = tr_s0();
    } else {
        call.op = NCG_OP_CALL_REL;
        call.sym = in->name;
    }
    ncg_lower_push(r, call);
    if (block) {
        NcgInst ad;
        memset(&ad, 0, sizeof(ad));
        ad.op = NCG_OP_ADD_RI;
        ad.dst = tr_sp();
        ad.imm = block;
        ncg_lower_push(r, ad);
    }
    if (in->dst >= 0)
        emit_store_vreg(r, in->dst, tr_ret());
}

void emit_binop_rr(NcgLowerResult *r, NcgOpcode op, int dst, int a, int b) {
    emit_load_vreg(r, tr_ret(), a);
    emit_load_vreg(r, tr_s1(), b);
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = op;
    i.dst = tr_ret();
    i.src = tr_s1();
    i.size = 8;
    ncg_lower_push(r, i);
    emit_store_vreg(r, dst, tr_ret());
}

void emit_unop(NcgLowerResult *r, NcgOpcode op, int dst, int a) {
    emit_load_vreg(r, tr_ret(), a);
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = op;
    i.dst = tr_ret();
    i.size = 8;
    ncg_lower_push(r, i);
    emit_store_vreg(r, dst, tr_ret());
}

void emit_cmp_set(NcgLowerResult *r, int dst, int a, int b, uint8_t setcc) {
    
    emit_load_vreg(r, tr_ret(), a);
    emit_load_vreg(r, tr_s1(), b);
    NcgInst cmp;
    memset(&cmp, 0, sizeof(cmp));
    cmp.op = NCG_OP_CMP_RR;
    cmp.dst = tr_ret();
    cmp.src = tr_s1();
    ncg_lower_push(r, cmp);
    
    int lab_true = ++r->max_label;
    int lab_done = ++r->max_label;
    NcgInst j;
    memset(&j, 0, sizeof(j));
    
    switch (setcc) {
        case 0: j.op = NCG_OP_JE_REL; break;
        case 1: j.op = NCG_OP_JNE_REL; break;
        case 2: j.op = NCG_OP_JL_REL; break;
        case 3: j.op = NCG_OP_JLE_REL; break;
        case 4: j.op = NCG_OP_JG_REL; break;
        case 5: j.op = NCG_OP_JGE_REL; break;
        case 6: j.op = NCG_OP_JB_REL; break;
        case 7: j.op = NCG_OP_JBE_REL; break;
        case 8: j.op = NCG_OP_JA_REL; break;
        case 9: j.op = NCG_OP_JAE_REL; break;
        default: j.op = NCG_OP_JE_REL; break;
    }
    j.label_id = lab_true;
    ncg_lower_push(r, j);
    ncg_lower_push(r, ncg_inst_mov_ri(tr_ret(), 0));
    {
        NcgInst jmp = ncg_inst_jmp(lab_done);
        ncg_lower_push(r, jmp);
    }
    ncg_lower_push(r, ncg_inst_label(lab_true));
    ncg_lower_push(r, ncg_inst_mov_ri(tr_ret(), 1));
    ncg_lower_push(r, ncg_inst_label(lab_done));
    emit_store_vreg(r, dst, tr_ret());
}

int map_ir_label(const IrFunc *fn, int ir_label, int *map, int mapn) {
    if (ir_label < 0) return -1;
    if (ir_label < mapn && map[ir_label] >= 0) return map[ir_label];
    (void)fn;
    return ir_label; 
}
