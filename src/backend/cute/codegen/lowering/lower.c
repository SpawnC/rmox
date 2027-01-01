//lower.c
//IR -> NcgInst lives in this file only 

//role: IR function to NcgInst sequence (native lowering).
//stack homes [rbp-8*(v+1)], SysV calls, generators, floats, bounds.
//expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include <stdlib.h>
#include <string.h>
#include "../../include/cute/machine.h"
#include <stdio.h>
#include "asm_native.h"

#include "../../include/cute/ir_bridge.h"

#include "../../include/cute/target.h"
#include "../../include/cute/regalloc.h"

//target role registers - do not hard-code RAX/RBP in new code.
static NcgReg tr_ret(void) { return ncg_target_current()->r_ret; }
static NcgReg tr_s0(void) { return ncg_target_current()->r_scratch0; }
static NcgReg tr_s1(void) { return ncg_target_current()->r_scratch1; }
static NcgReg tr_fp(void) { return ncg_target_current()->r_fp; }
static NcgReg tr_sp(void) { return ncg_target_current()->r_sp; }
static NcgReg tr_arg(int i) {
    const NcgTarget *t = ncg_target_current();
    if (i < 0 || i >= t->call_arg_regs) return t->r_ret;
    return t->r_arg[i];
}
static NcgReg tr_ret_hi(void) {
    return ncg_target_current()->r_ret_hi;
}
static int tr_callee_n(void) {
    return ncg_target_current()->n_callee;
}
static NcgReg tr_callee(int i) {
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

static char *ncg_unescape(const char *s) {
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
static int32_t vreg_home(int vreg) {
    return -8 * (vreg + 1);
}

static int32_t spill_disp(NcgLowerResult *r, int spill_idx) {
    (void)r;
    //spill_idx is treated as a vreg id after regalloc rewrite below
    return vreg_home(spill_idx);
}

static int vreg_is_reg(NcgLowerResult *r, int v) {
    return v >= 0 && v < r->n_vregs && r->vreg_map[v] >= 0;
}

static NcgReg vreg_reg(NcgLowerResult *r, int v) {
    return (NcgReg)r->vreg_map[v];
}

static int vreg_spill(NcgLowerResult *r, int v) {
    (void)r;
    //home is keyed by vreg id, not by spill order
    return v;
}

static void emit_load_vreg(NcgLowerResult *r, NcgReg dest, int vreg) {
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

static void emit_store_vreg(NcgLowerResult *r, int vreg, NcgReg src) {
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
static int ncg_regalloc(NcgLowerResult *r, const IrFunc *fn) {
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
static void emit_epilogue(NcgLowerResult *r) {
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
static void emit_call(NcgLowerResult *r, const IrFunc *fn, int idx) {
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

static void emit_binop_rr(NcgLowerResult *r, NcgOpcode op, int dst, int a, int b) {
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

static void emit_unop(NcgLowerResult *r, NcgOpcode op, int dst, int a) {
    emit_load_vreg(r, tr_ret(), a);
    NcgInst i;
    memset(&i, 0, sizeof(i));
    i.op = op;
    i.dst = tr_ret();
    i.size = 8;
    ncg_lower_push(r, i);
    emit_store_vreg(r, dst, tr_ret());
}

static void emit_cmp_set(NcgLowerResult *r, int dst, int a, int b, uint8_t setcc) {
    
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

static int map_ir_label(const IrFunc *fn, int ir_label, int *map, int mapn) {
    if (ir_label < 0) return -1;
    if (ir_label < mapn && map[ir_label] >= 0) return map[ir_label];
    (void)fn;
    return ir_label; 
}

int ncg_lower_func(Compiler *c, const IrModule *mod, const IrFunc *fn, NcgLowerResult *out) {
    (void)c;
    if (!fn || !out) return -1;
    ncg_lower_result_init(out);
    if (ncg_regalloc(out, fn) != 0) return -1;
    out->frame_slots = out->n_vregs > 0 ? out->n_vregs : 1;

    //callee-save from target; only those used by RA assignment
    int save_mask = 0;
    int ncal = tr_callee_n();
    if (ncal > 12) ncal = 12;
    for (int v = 0; v < out->n_vregs; v++) {
        if (!vreg_is_reg(out, v)) continue;
        NcgReg pr = vreg_reg(out, v);
        for (int ci = 0; ci < ncal; ci++)
            if (pr == tr_callee(ci)) save_mask |= (1 << ci);
    }
    int nsav = 0;
    for (int ci = 0; ci < ncal; ci++) if (save_mask & (1 << ci)) nsav++;
    out->callee_save_mask = save_mask;
    out->error = 0;

    ncg_lower_push(out, ncg_inst_push(tr_fp()));
    ncg_lower_push(out, ncg_inst_mov_rr(tr_fp(), tr_sp()));
    {
        int64_t bytes = (int64_t)(out->frame_slots + nsav) * 8;
        int is_a64 = ncg_target_is_aarch64(ncg_target_current());
        //x86: push rbp is 8 bytes -> SP misaligned; round frame to 16.
        //a64: push saves fp+lr (16 bytes) -> SP stays aligned; still
        //keep frame multiple of 16 (AAPCS64).
        if (bytes % 16 != 0) bytes = (bytes + 15) & ~15;
        if (!is_a64 && bytes < 16) bytes = 16;
        if (is_a64 && bytes < 0) bytes = 0;
        if (bytes > 0)
            ncg_lower_push(out, ncg_inst_sub_ri(tr_sp(), bytes));
    }
    {
        int slot = out->frame_slots;
        for (int ci = 0; ci < ncal; ci++) {
            if (!(save_mask & (1 << ci))) continue;
            NcgInst st; memset(&st,0,sizeof(st));
            st.op = NCG_OP_MOV_MR; st.src = tr_callee(ci); st.base = tr_fp();
            st.disp = -8 * (slot + 1);
            ncg_lower_push(out, st);
            slot++;
        }
    }

    
    //incoming args: first call_arg_regs in registers, rest on stack
    //at [fp+16 + 8*k] (after saved fp[/lr] pair on both targets).
    {
        int nreg = ncg_target_current()->call_arg_regs;
        if (nreg < 0) nreg = 0;
        if (nreg > 8) nreg = 8;
        NcgReg argregs[8];
        for (int i = 0; i < nreg; i++)
            argregs[i] = tr_arg(i);
        for (int i = 0; i < fn->n_params && i < nreg; i++)
            emit_store_vreg(out, i, argregs[i]);
        for (int i = nreg; i < fn->n_params; i++) {
            NcgInst ld;
            memset(&ld, 0, sizeof(ld));
            ld.op = NCG_OP_MOV_RM;
            ld.dst = tr_ret();
            ld.base = tr_fp();
            ld.disp = 16 + (i - nreg) * 8;
            ncg_lower_push(out, ld);
            emit_store_vreg(out, i, tr_ret());
        }
    }
    //gc functions: enter policy, root frame, conservative stack scan [sp, fp)
    if (fn->is_gc) {
        NcgInst call; memset(&call, 0, sizeof(call));
        call.op = NCG_OP_CALL_REL;
        call.sym = "gc_enter_gc_func";
        call.label_id = -1;
        ncg_lower_push(out, call);
        ncg_lower_push(out, ncg_inst_mov_rr(tr_arg(0), tr_sp()));
        ncg_lower_push(out, ncg_inst_mov_rr(tr_arg(1), tr_fp()));
        memset(&call, 0, sizeof(call));
        call.op = NCG_OP_CALL_REL;
        call.sym = "gc_set_stack_bounds";
        call.label_id = -1;
        ncg_lower_push(out, call);
    }

    int *label_map = NULL;
    int label_map_n = 0;
    for (int i = 0; i < fn->inst_count; i++) {
        if (fn->insts[i].op == IR_LABEL && fn->insts[i].imm + 1 > label_map_n)
            label_map_n = (int)fn->insts[i].imm + 1;
    }
    if (label_map_n < 1) label_map_n = 1;
    label_map = (int *)malloc(sizeof(int) * (size_t)label_map_n);
    for (int i = 0; i < label_map_n; i++) label_map[i] = -1;

    
    for (int i = 0; i < fn->inst_count; i++) {
        if (fn->insts[i].op == IR_LABEL) {
            int id = (int)fn->insts[i].imm;
            if (id >= 0 && id < label_map_n && label_map[id] < 0)
                label_map[id] = ++out->max_label;
        }
    }

    //generator resume (after label_map so jump targets are valid ncg labels).
    if (fn->is_gen && fn->name) {
        char stname[128], svname[128];
        snprintf(stname, sizeof stname, "gen_%s_state", fn->name);
        snprintf(svname, sizeof svname, "gen_%s_save", fn->name);
        {
            NcgInst lea; memset(&lea,0,sizeof(lea));
            lea.op = NCG_OP_LEA_RIP; lea.dst = tr_ret(); lea.sym = ncg_strdup(stname);
            ncg_lower_push(out, lea);
        }
        {
            NcgInst ld; memset(&ld,0,sizeof(ld));
            ld.op = NCG_OP_MOV_RM; ld.dst = tr_ret(); ld.base = tr_ret(); ld.disp = 0;
            ncg_lower_push(out, ld);
        }
        {
            NcgInst te; memset(&te,0,sizeof(te));
            te.op = NCG_OP_TEST_RR; te.dst = tr_ret(); te.src = tr_ret();
            ncg_lower_push(out, te);
        }
        int lab_body = ++out->max_label;
        ncg_lower_push(out, ncg_inst_jz(lab_body));
        {
            NcgInst lea; memset(&lea,0,sizeof(lea));
            lea.op = NCG_OP_LEA_RIP; lea.dst = tr_s1(); lea.sym = ncg_strdup(svname);
            ncg_lower_push(out, lea);
        }
        for (int v = 0; v < out->n_vregs; v++) {
            NcgInst ld; memset(&ld,0,sizeof(ld));
            ld.op = NCG_OP_MOV_RM; ld.dst = tr_arg(2); ld.base = tr_s1();
            ld.disp = v * 8;
            ncg_lower_push(out, ld);
            emit_store_vreg(out, v, tr_arg(2));
        }
        for (int yi = 0; yi < fn->yield_count; yi++) {
            int irl = fn->yield_labels[yi];
            int nlab = (irl >= 0 && irl < label_map_n) ? label_map[irl] : -1;
            if (nlab < 0) continue;
            NcgInst cmp; memset(&cmp,0,sizeof(cmp));
            cmp.op = NCG_OP_CMP_RI; cmp.dst = tr_ret(); cmp.imm = yi + 1;
            ncg_lower_push(out, cmp);
            NcgInst je; memset(&je,0,sizeof(je));
            je.op = NCG_OP_JE_REL; je.label_id = nlab;
            ncg_lower_push(out, je);
        }
        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
        emit_epilogue(out);
        ncg_lower_push(out, ncg_inst_label(lab_body));
    }

    for (int i = 0; i < fn->inst_count; i++) {
        const IrInst *in = &fn->insts[i];
        switch (in->op) {
            case IR_NOP:
            case IR_COMMENT: {
                //struct multi-field abi helpers
                if (in->name && strcmp(in->name, "__capture_rdx") == 0) {
                    emit_store_vreg(out, in->dst, tr_ret_hi());
                } else if (in->name && strcmp(in->name, "__load_sret") == 0) {
                    {
                        NcgInst lea; memset(&lea,0,sizeof(lea));
                        lea.op = NCG_OP_LEA_RIP; lea.dst = tr_ret();
                        lea.sym = "__rmox_sret";
                        ncg_lower_push(out, lea);
                    }
                    if (in->imm) {
                        NcgInst ad; memset(&ad,0,sizeof(ad));
                        ad.op = NCG_OP_ADD_RI; ad.dst = tr_ret(); ad.imm = in->imm * 8;
                        ncg_lower_push(out, ad);
                    }
                    {
                        NcgInst ld; memset(&ld,0,sizeof(ld));
                        ld.op = NCG_OP_MOV_RM; ld.dst = tr_s1(); ld.base = tr_ret(); ld.disp = 0;
                        ncg_lower_push(out, ld);
                    }
                    emit_store_vreg(out, in->dst, tr_s1());
                } else if (in->name && strcmp(in->name, "__store_sret") == 0) {
                    emit_load_vreg(out, tr_s1(), in->a);
                    {
                        NcgInst lea; memset(&lea,0,sizeof(lea));
                        lea.op = NCG_OP_LEA_RIP; lea.dst = tr_ret();
                        lea.sym = "__rmox_sret";
                        ncg_lower_push(out, lea);
                    }
                    if (in->imm) {
                        NcgInst ad; memset(&ad,0,sizeof(ad));
                        ad.op = NCG_OP_ADD_RI; ad.dst = tr_ret(); ad.imm = in->imm * 8;
                        ncg_lower_push(out, ad);
                    }
                    {
                        NcgInst st; memset(&st,0,sizeof(st));
                        st.op = NCG_OP_MOV_MR; st.src = tr_s1(); st.base = tr_ret(); st.disp = 0;
                        ncg_lower_push(out, st);
                    }
                } else if (in->name && in->name[0] == '!') {
                    //inline asm from AST_ASM (text after leading '!').
                    //restricted dialect - see asm_native.c.
                    char err[256];
                    if (!ncg_target_is_x86_64(ncg_target_current())) {
                        fprintf(stderr, "rmoxc: inline asm is x86_64 only, function %s\n",
                                fn->name ? fn->name : "?");
                        out->error = 1;
                    } else if (ncg_inline_asm_lower(out, in->name + 1, err, (int)sizeof err) != 0) {
                        fprintf(stderr, "rmoxc: inline asm: %s\n", err);
                        out->error = 1;
                    }
                }
                break;
            }
            case IR_YIELD: {
                //save all vregs into gen_<fn>_save, set gen_<fn>_state = resume index,
                //return yielded value in RAX.
                int resume = (int)in->imm;
                int yidx = 0;
                for (int yi = 0; yi < fn->yield_count; yi++) {
                    if (fn->yield_labels[yi] == resume) { yidx = yi + 1; break; }
                }
                char stname[128], svname[128];
                const char *fnn = fn->name ? fn->name : "anon";
                snprintf(stname, sizeof stname, "gen_%s_state", fnn);
                snprintf(svname, sizeof svname, "gen_%s_save", fnn);
                {
                    NcgInst lea; memset(&lea,0,sizeof(lea));
                    lea.op = NCG_OP_LEA_RIP; lea.dst = tr_s1(); lea.sym = ncg_strdup(svname);
                    ncg_lower_push(out, lea);
                }
                for (int v = 0; v < out->n_vregs; v++) {
                    emit_load_vreg(out, tr_ret(), v);
                    NcgInst st; memset(&st,0,sizeof(st));
                    st.op = NCG_OP_MOV_MR; st.src = tr_ret(); st.base = tr_s1();
                    st.disp = v * 8;
                    ncg_lower_push(out, st);
                }
                {
                    NcgInst lea; memset(&lea,0,sizeof(lea));
                    lea.op = NCG_OP_LEA_RIP; lea.dst = tr_s1(); lea.sym = ncg_strdup(stname);
                    ncg_lower_push(out, lea);
                }
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), yidx));
                {
                    NcgInst st; memset(&st,0,sizeof(st));
                    st.op = NCG_OP_MOV_MR; st.src = tr_ret(); st.base = tr_s1(); st.disp = 0;
                    ncg_lower_push(out, st);
                }
                if (in->a >= 0)
                    emit_load_vreg(out, tr_ret(), in->a);
                else
                    ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                emit_epilogue(out);
                break;
            }
            case IR_LABEL: {
                int lab = map_ir_label(fn, (int)in->imm, label_map, label_map_n);
                if (lab < 0) lab = ++out->max_label;
                ncg_lower_push(out, ncg_inst_label(lab));
                break;
            }
            case IR_IMM:
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), in->imm));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            case IR_COPY:
                emit_load_vreg(out, tr_ret(), in->a);
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            case IR_ADD:
                emit_binop_rr(out, NCG_OP_ADD_RR, in->dst, in->a, in->b);
                break;
            case IR_SUB:
                emit_binop_rr(out, NCG_OP_SUB_RR, in->dst, in->a, in->b);
                break;
            case IR_MUL:
                emit_binop_rr(out, NCG_OP_IMUL_RR, in->dst, in->a, in->b);
                break;
            case IR_BAND:
                emit_binop_rr(out, NCG_OP_AND_RR, in->dst, in->a, in->b);
                break;
            case IR_BOR:
                emit_binop_rr(out, NCG_OP_OR_RR, in->dst, in->a, in->b);
                break;
            case IR_BXOR:
                emit_binop_rr(out, NCG_OP_XOR_RR, in->dst, in->a, in->b);
                break;
            case IR_NEG:
                emit_unop(out, NCG_OP_NEG, in->dst, in->a);
                break;
            case IR_BNOT:
                emit_unop(out, NCG_OP_NOT, in->dst, in->a);
                break;
            case IR_NOT: {
                //logical not: x == 0 ? 1 : 0
                emit_load_vreg(out, tr_ret(), in->a);
                {
                    NcgInst te; memset(&te, 0, sizeof(te));
                    te.op = NCG_OP_TEST_RR; te.dst = tr_ret(); te.src = tr_ret();
                    ncg_lower_push(out, te);
                }
                int lab1 = ++out->max_label;
                int labd = ++out->max_label;
                ncg_lower_push(out, ncg_inst_jz(lab1));
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                ncg_lower_push(out, ncg_inst_jmp(labd));
                ncg_lower_push(out, ncg_inst_label(lab1));
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                ncg_lower_push(out, ncg_inst_label(labd));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_SHL:
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                {
                    NcgInst sh;
                    memset(&sh, 0, sizeof(sh));
                    sh.op = NCG_OP_SHL_RC;
                    sh.dst = tr_ret();
                    sh.src = tr_s1();
                    ncg_lower_push(out, sh);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            case IR_SHR:
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                {
                    NcgInst sh;
                    memset(&sh, 0, sizeof(sh));
                    sh.op = in->imm ? NCG_OP_SHR_RC : NCG_OP_SAR_RC;
                    sh.dst = tr_ret();
                    sh.src = tr_s1();
                    ncg_lower_push(out, sh);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            case IR_DIV:
            case IR_MOD: {
                //divide / modulo - target specific.
                //x86_64: CQO + IDIV (quot RAX, rem RDX)
                //aarch64: SDIV; mod via quot*divisor subtracted from dividend
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                {
                    NcgInst te; memset(&te, 0, sizeof(te));
                    te.op = NCG_OP_TEST_RR; te.dst = tr_s1(); te.src = tr_s1();
                    ncg_lower_push(out, te);
                }
                int lab_ok = ++out->max_label;
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNZ_REL, .label_id = lab_ok });
                {
                    NcgInst call; memset(&call, 0, sizeof(call));
                    call.op = NCG_OP_CALL_REL;
                    call.sym = "__rmox_div0";
                    call.label_id = -1;
                    ncg_lower_push(out, call);
                }
                ncg_lower_push(out, ncg_inst_label(lab_ok));
                int lab_div = ++out->max_label, lab_end = ++out->max_label;
                if (!in->imm) {
                    //x / -1 is -x and x % -1 is 0; idiv would fault on INT64_MIN
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_CMP_RI, .dst = tr_s1(), .imm = -1 });
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNE_REL, .label_id = lab_div });
                    if (in->op == IR_MOD)
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                    else
                        ncg_lower_push(out, (NcgInst){ .op = NCG_OP_NEG, .dst = tr_ret(), .size = 8 });
                    ncg_lower_push(out, ncg_inst_jmp(lab_end));
                    ncg_lower_push(out, ncg_inst_label(lab_div));
                }
                {
                    NcgInst d;
                    memset(&d, 0, sizeof(d));
                    if (in->imm) {
                        d.op = in->op == IR_MOD ? NCG_OP_UREM : NCG_OP_UDIV;
                    } else {
                        d.op = in->op == IR_MOD ? NCG_OP_SREM : NCG_OP_SDIV;
                    }
                    d.dst = tr_ret();
                    d.src = tr_s1();
                    ncg_lower_push(out, d);
                }
                ncg_lower_push(out, ncg_inst_label(lab_end));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_CMPEQ:
                emit_cmp_set(out, in->dst, in->a, in->b, 0);
                break;
            case IR_CMPNE:
                emit_cmp_set(out, in->dst, in->a, in->b, 1);
                break;
            case IR_CMPLT:
                emit_cmp_set(out, in->dst, in->a, in->b, in->imm ? 6 : 2);
                break;
            case IR_CMPLE:
                emit_cmp_set(out, in->dst, in->a, in->b, in->imm ? 7 : 3);
                break;
            case IR_CMPGT:
                emit_cmp_set(out, in->dst, in->a, in->b, in->imm ? 8 : 4);
                break;
            case IR_CMPGE:
                emit_cmp_set(out, in->dst, in->a, in->b, in->imm ? 9 : 5);
                break;
            case IR_AND: {
                
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                NcgInst t1 = { .op = NCG_OP_TEST_RR, .dst = tr_ret(), .src = tr_ret() };
                ncg_lower_push(out, t1);
                int lab0 = ++out->max_label, labd = ++out->max_label;
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JZ_REL, .label_id = lab0 });
                NcgInst t2 = { .op = NCG_OP_TEST_RR, .dst = tr_s1(), .src = tr_s1() };
                ncg_lower_push(out, t2);
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JZ_REL, .label_id = lab0 });
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                ncg_lower_push(out, ncg_inst_jmp(labd));
                ncg_lower_push(out, ncg_inst_label(lab0));
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                ncg_lower_push(out, ncg_inst_label(labd));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_OR: {
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                NcgInst t1 = { .op = NCG_OP_TEST_RR, .dst = tr_ret(), .src = tr_ret() };
                ncg_lower_push(out, t1);
                int lab1 = ++out->max_label, labd = ++out->max_label;
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNZ_REL, .label_id = lab1 });
                NcgInst t2 = { .op = NCG_OP_TEST_RR, .dst = tr_s1(), .src = tr_s1() };
                ncg_lower_push(out, t2);
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNZ_REL, .label_id = lab1 });
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                ncg_lower_push(out, ncg_inst_jmp(labd));
                ncg_lower_push(out, ncg_inst_label(lab1));
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                ncg_lower_push(out, ncg_inst_label(labd));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_JMP: {
                int lab = map_ir_label(fn, (int)in->imm, label_map, label_map_n);
                ncg_lower_push(out, ncg_inst_jmp(lab));
                break;
            }
            case IR_JZ: {
                emit_load_vreg(out, tr_ret(), in->a);
                NcgInst t = { .op = NCG_OP_TEST_RR, .dst = tr_ret(), .src = tr_ret() };
                ncg_lower_push(out, t);
                int lab = map_ir_label(fn, (int)in->imm, label_map, label_map_n);
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JZ_REL, .label_id = lab });
                break;
            }
            case IR_JNZ: {
                emit_load_vreg(out, tr_ret(), in->a);
                NcgInst t = { .op = NCG_OP_TEST_RR, .dst = tr_ret(), .src = tr_ret() };
                ncg_lower_push(out, t);
                int lab = map_ir_label(fn, (int)in->imm, label_map, label_map_n);
                ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNZ_REL, .label_id = lab });
                break;
            }
            case IR_RET:
                //return path:
                //1) optional gen state clear
                //2) stash return vreg into ret reg (RAX/x0) and optional hi
                //3) restore callee-saves (must not clobber ret reg)
                //4) tear frame and RET
                if (fn->is_gc) {
                    NcgInst gl; memset(&gl, 0, sizeof(gl));
                    gl.op = NCG_OP_CALL_REL;
                    gl.sym = "gc_clear_stack_bounds";
                    gl.label_id = -1;
                    ncg_lower_push(out, gl);
                    memset(&gl, 0, sizeof(gl));
                    gl.op = NCG_OP_CALL_REL;
                    gl.sym = "gc_leave_gc_func";
                    gl.label_id = -1;
                    ncg_lower_push(out, gl);
                }
                if (fn->is_gen && fn->name) {
                    char stname[128];
                    snprintf(stname, sizeof stname, "gen_%s_state", fn->name);
                    NcgInst lea; memset(&lea,0,sizeof(lea));
                    lea.op = NCG_OP_LEA_RIP; lea.dst = tr_s1(); lea.sym = ncg_strdup(stname);
                    ncg_lower_push(out, lea);
                    ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                    NcgInst st; memset(&st,0,sizeof(st));
                    st.op = NCG_OP_MOV_MR; st.src = tr_ret(); st.base = tr_s1(); st.disp = 0;
                    ncg_lower_push(out, st);
                }
                //load return value into ABI return register first
                if (in->a >= 0)
                    emit_load_vreg(out, tr_ret(), in->a);
                else
                    ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                if (in->imm >= 2) {
                    if (in->b >= 0)
                        emit_load_vreg(out, tr_ret_hi(), in->b);
                    else
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret_hi(), 0));
                }
                emit_epilogue(out);
                break;
            case IR_LOAD:
                if (in->b > 0) {
                    //array element load.
                    //in->a = index vreg, in->b = length, in->imm = base vreg
                    //element i lives at [rbp - 8*(base - i + 1)] in emit;
                    //with upward indexing from base slot: home(base) + i*8
                    //only if a[0] is at base and a[i] at base-i in vreg space.
                    //emit does: lea rbx, [rbp+slot(base)]; add rbx, index*8
                    int base = (int)in->imm;
                    int alen = in->b;
                    emit_load_vreg(out, tr_ret(), in->a);
                    //bounds: 0 <= index < length, else __rmox_bounds
                    {
                        NcgInst cmp; memset(&cmp,0,sizeof(cmp));
                        cmp.op = NCG_OP_CMP_RI; cmp.dst = tr_ret(); cmp.imm = alen;
                        ncg_lower_push(out, cmp);
                    }
                    int lab_ok = ++out->max_label;
                    int lab_bad = ++out->max_label;
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JB_REL, .label_id = lab_ok });
                    //also reject negative via signed check path: jae covers unsigned >= len
                    ncg_lower_push(out, ncg_inst_label(lab_bad));
                    {
                        NcgInst call; memset(&call,0,sizeof(call));
                        call.op = NCG_OP_CALL_REL; call.sym = "__rmox_bounds"; call.label_id = -1;
                        ncg_lower_push(out, call);
                    }
                    ncg_lower_push(out, ncg_inst_label(lab_ok));
                    {
                        NcgInst sh; memset(&sh,0,sizeof(sh));
                        sh.op = NCG_OP_SHL_RI; sh.dst = tr_ret(); sh.imm = 3;
                        ncg_lower_push(out, sh);
                    }
                    {
                        NcgInst lea; memset(&lea,0,sizeof(lea));
                        lea.op = NCG_OP_LEA; lea.dst = tr_s1(); lea.base = tr_fp();
                        //array storage is consecutive locals at [rbp-8*(vreg+1)]
                        lea.disp = -8 * (base + 1);
                        ncg_lower_push(out, lea);
                    }
                    {
                        NcgInst ad; memset(&ad,0,sizeof(ad));
                        ad.op = NCG_OP_ADD_RR; ad.dst = tr_s1(); ad.src = tr_ret();
                        ncg_lower_push(out, ad);
                    }
                    {
                        NcgInst ld; memset(&ld,0,sizeof(ld));
                        ld.op = NCG_OP_MOV_RM; ld.dst = tr_ret(); ld.base = tr_s1(); ld.disp = 0;
                        ncg_lower_push(out, ld);
                    }
                    emit_store_vreg(out, in->dst, tr_ret());
                } else {
                    emit_load_vreg(out, tr_ret(), in->a);
                    //null check before dereference
                    {
                        NcgInst cmp; memset(&cmp,0,sizeof(cmp));
                        cmp.op = NCG_OP_CMP_RI; cmp.dst = tr_ret(); cmp.imm = 0;
                        ncg_lower_push(out, cmp);
                        int lab_ok = ++out->max_label;
                        int lab_bad = ++out->max_label;
                        ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNE_REL, .label_id = lab_ok });
                        ncg_lower_push(out, ncg_inst_label(lab_bad));
                        {
                            NcgInst call; memset(&call,0,sizeof(call));
                            call.op = NCG_OP_CALL_REL; call.sym = "__rmox_null"; call.label_id = -1;
                            ncg_lower_push(out, call);
                        }
                        ncg_lower_push(out, ncg_inst_label(lab_ok));
                    }
                    if (in->imm != 0) {
                        NcgInst ad; memset(&ad,0,sizeof(ad));
                        ad.op = NCG_OP_ADD_RI; ad.dst = tr_ret(); ad.imm = in->imm;
                        ncg_lower_push(out, ad);
                    }
                    {
                        NcgInst ld; memset(&ld,0,sizeof(ld));
                        if (in->name && strcmp(in->name, "byte") == 0)
                            ld.op = NCG_OP_MOVZX8_RM;
                        else
                            ld.op = NCG_OP_MOV_RM;
                        ld.dst = tr_s1(); ld.base = tr_ret(); ld.disp = 0;
                        ncg_lower_push(out, ld);
                    }
                    emit_store_vreg(out, in->dst, tr_s1());
                }
                break;
            case IR_STORE:
                if (in->name && strcmp(in->name, "ptr") == 0) {
                    emit_load_vreg(out, tr_ret(), in->a);
                    //null check before store through pointer
                    {
                        NcgInst cmp; memset(&cmp,0,sizeof(cmp));
                        cmp.op = NCG_OP_CMP_RI; cmp.dst = tr_ret(); cmp.imm = 0;
                        ncg_lower_push(out, cmp);
                        int lab_ok = ++out->max_label;
                        int lab_bad = ++out->max_label;
                        ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JNE_REL, .label_id = lab_ok });
                        ncg_lower_push(out, ncg_inst_label(lab_bad));
                        {
                            NcgInst call; memset(&call,0,sizeof(call));
                            call.op = NCG_OP_CALL_REL; call.sym = "__rmox_null"; call.label_id = -1;
                            ncg_lower_push(out, call);
                        }
                        ncg_lower_push(out, ncg_inst_label(lab_ok));
                    }
                    emit_load_vreg(out, tr_s1(), in->b);
                    {
                        NcgInst st; memset(&st,0,sizeof(st));
                        st.op = NCG_OP_MOV_MR; st.src = tr_s1(); st.base = tr_ret(); st.disp = 0;
                        ncg_lower_push(out, st);
                    }
                } else {
                    int base = (int)in->imm;
                    int alen = (in->name && in->name[0]) ? atoi(in->name) : 0;
                    emit_load_vreg(out, tr_ret(), in->a);
                    //array store bounds: same as IR_LOAD (0 <= idx < alen).
                    if (alen > 0) {
                        NcgInst cmp; memset(&cmp,0,sizeof(cmp));
                        cmp.op = NCG_OP_CMP_RI; cmp.dst = tr_ret(); cmp.imm = alen;
                        ncg_lower_push(out, cmp);
                        int lab_ok = ++out->max_label;
                        int lab_bad = ++out->max_label;
                        ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JB_REL, .label_id = lab_ok });
                        ncg_lower_push(out, ncg_inst_label(lab_bad));
                        {
                            NcgInst call; memset(&call,0,sizeof(call));
                            call.op = NCG_OP_CALL_REL; call.sym = "__rmox_bounds"; call.label_id = -1;
                            ncg_lower_push(out, call);
                        }
                        ncg_lower_push(out, ncg_inst_label(lab_ok));
                    }
                    {
                        NcgInst sh; memset(&sh,0,sizeof(sh));
                        sh.op = NCG_OP_SHL_RI; sh.dst = tr_ret(); sh.imm = 3;
                        ncg_lower_push(out, sh);
                    }
                    {
                        NcgInst lea; memset(&lea,0,sizeof(lea));
                        lea.op = NCG_OP_LEA; lea.dst = tr_s1(); lea.base = tr_fp();
                        lea.disp = -8 * (base + 1);
                        ncg_lower_push(out, lea);
                    }
                    {
                        NcgInst ad; memset(&ad,0,sizeof(ad));
                        ad.op = NCG_OP_ADD_RR; ad.dst = tr_s1(); ad.src = tr_ret();
                        ncg_lower_push(out, ad);
                    }
                    emit_load_vreg(out, tr_ret(), in->b);
                    {
                        NcgInst st; memset(&st,0,sizeof(st));
                        st.op = NCG_OP_MOV_MR; st.src = tr_ret(); st.base = tr_s1(); st.disp = 0;
                        ncg_lower_push(out, st);
                    }
                }
                break;
            case IR_LEA_LOCAL: {
                //address of a local slot. Always [rbp - 8*(v+1)].
                int v = in->a >= 0 ? in->a : in->dst;
                NcgInst lea;
                memset(&lea, 0, sizeof(lea));
                lea.op = NCG_OP_LEA;
                lea.dst = tr_ret();
                lea.base = tr_fp();
                lea.disp = vreg_home(v);
                ncg_lower_push(out, lea);
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_ARG:
                //collected at IR_CALL by scanning backwards
                break;
            case IR_CALL:
            case IR_CALL_INDIRECT:
                emit_call(out, fn, i);
                break;
            case IR_LEA_FUNC: {
                //function address via lea rip / reloc to symbol name
                NcgInst lea;
                memset(&lea, 0, sizeof(lea));
                lea.op = NCG_OP_LEA_RIP;
                lea.dst = tr_ret();
                lea.sym = in->name ? in->name : "";
                ncg_lower_push(out, lea);
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_LEA_STR: {
                int sid = (int)in->imm;
                const char *s = "";
                if (mod && sid >= 0 && sid < mod->string_count && mod->strings[sid])
                    s = mod->strings[sid];
                if (out->str_ref_count >= out->str_ref_cap) {
                    int ncap = out->str_ref_cap ? out->str_ref_cap * 2 : 8;
                    out->str_refs = (NcgStrRef *)realloc(out->str_refs, sizeof(NcgStrRef) * (size_t)ncap);
                    out->str_ref_cap = ncap;
                }
                int sri = out->str_ref_count;
                static int str_uid = 0;
                char nm[64];
                snprintf(nm, sizeof nm, ".Lstr_%d", str_uid++);
                out->str_refs[sri].inst_index = (size_t)out->inst_count;
                out->str_refs[sri].str_id = sid;
                out->str_refs[sri].bytes = ncg_unescape(s);
                out->str_ref_count++;
                NcgInst lea;
                memset(&lea, 0, sizeof(lea));
                lea.op = NCG_OP_LEA_RIP;
                lea.dst = tr_ret();
                lea.sym = ncg_strdup(nm);
                ncg_lower_push(out, lea);
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_FIMM:
                ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), (int64_t)(in->imm & 0xffffffffu)));
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: {
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                {
                    NcgInst m0; memset(&m0,0,sizeof(m0));
                    m0.op = NCG_OP_MOVD_XR; m0.dst = (NcgReg)0; m0.src = tr_ret();
                    ncg_lower_push(out, m0);
                    NcgInst m1; memset(&m1,0,sizeof(m1));
                    m1.op = NCG_OP_MOVD_XR; m1.dst = (NcgReg)1; m1.src = tr_s1();
                    ncg_lower_push(out, m1);
                    NcgInst op; memset(&op,0,sizeof(op));
                    if (in->op == IR_FADD) op.op = NCG_OP_ADDSS;
                    else if (in->op == IR_FSUB) op.op = NCG_OP_SUBSS;
                    else if (in->op == IR_FMUL) op.op = NCG_OP_MULSS;
                    else op.op = NCG_OP_DIVSS;
                    op.dst = (NcgReg)0; op.src = (NcgReg)1;
                    ncg_lower_push(out, op);
                    NcgInst mx; memset(&mx,0,sizeof(mx));
                    mx.op = NCG_OP_MOVD_RX; mx.dst = tr_ret(); mx.src = (NcgReg)0;
                    ncg_lower_push(out, mx);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_FNEG: {
                emit_load_vreg(out, tr_ret(), in->a);
                ncg_lower_push(out, ncg_inst_mov_ri(tr_s1(), (int64_t)0x80000000u));
                {
                    NcgInst x; memset(&x,0,sizeof(x));
                    x.op = NCG_OP_XOR_RR; x.dst = tr_ret(); x.src = tr_s1();
                    ncg_lower_push(out, x);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_FCMPEQ: case IR_FCMPNE: case IR_FCMPLT: case IR_FCMPLE:
            case IR_FCMPGT: case IR_FCMPGE: {
                emit_load_vreg(out, tr_ret(), in->a);
                emit_load_vreg(out, tr_s1(), in->b);
                {
                    NcgInst m0; memset(&m0,0,sizeof(m0));
                    m0.op = NCG_OP_MOVD_XR; m0.dst = (NcgReg)0; m0.src = tr_ret();
                    ncg_lower_push(out, m0);
                    NcgInst m1; memset(&m1,0,sizeof(m1));
                    m1.op = NCG_OP_MOVD_XR; m1.dst = (NcgReg)1; m1.src = tr_s1();
                    ncg_lower_push(out, m1);
                    NcgInst u; memset(&u,0,sizeof(u));
                    u.op = NCG_OP_UCOMISS; u.dst = (NcgReg)0; u.src = (NcgReg)1;
                    ncg_lower_push(out, u);
                }
                {
                    //ucomiss: unordered sets PF. Equality needs ZF=1 and PF=0.
                    //we emit: for EQ, jump if neither (jp -> false path).
                    int lab_t = ++out->max_label, lab_d = ++out->max_label;
                    int lab_u = ++out->max_label;
                    //unordered (NaN): PF=1. Always branch away before JB/JBE
                    //which would otherwise treat CF=1 as "less".
                    {
                        NcgInst jp; memset(&jp,0,sizeof(jp));
                        jp.op = NCG_OP_JP_REL; jp.label_id = lab_u;
                        ncg_lower_push(out, jp);
                    }
                    {
                        NcgOpcode jop = NCG_OP_JE_REL;
                        if (in->op == IR_FCMPNE) jop = NCG_OP_JNE_REL;
                        if (in->op == IR_FCMPLT) jop = NCG_OP_JB_REL;
                        if (in->op == IR_FCMPLE) jop = NCG_OP_JBE_REL;
                        if (in->op == IR_FCMPGT) jop = NCG_OP_JA_REL;
                        if (in->op == IR_FCMPGE) jop = NCG_OP_JAE_REL;
                        NcgInst j; memset(&j,0,sizeof(j)); j.op = jop; j.label_id = lab_t;
                        ncg_lower_push(out, j);
                    }
                    if (in->op == IR_FCMPNE) {
                        //fall-through means equal: false. NE is true on unordered
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_u));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_t));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                        ncg_lower_push(out, ncg_inst_label(lab_d));
                    } else if (in->op == IR_FCMPEQ) {
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_u));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_t));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                        ncg_lower_push(out, ncg_inst_label(lab_d));
                    } else {
                        //ordered compares: unordered -> false
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_u));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
                        ncg_lower_push(out, ncg_inst_jmp(lab_d));
                        ncg_lower_push(out, ncg_inst_label(lab_t));
                        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 1));
                        ncg_lower_push(out, ncg_inst_label(lab_d));
                    }
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_I2F: {
                //signed: cvtsi2ss. unsigned with bit63: (x>>1) as float * 2
                emit_load_vreg(out, tr_ret(), in->a);
                if (in->imm) {
                    int lab_hi = ++out->max_label, lab_done = ++out->max_label;
                    //cmp reg, 0 — JS if sign set
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_CMP_RI, .dst = tr_ret(), .imm = 0 });
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JL_REL, .label_id = lab_hi });
                    {
                        NcgInst c; memset(&c,0,sizeof(c));
                        c.op = NCG_OP_CVTSI2SS; c.dst = (NcgReg)0; c.src = tr_ret();
                        ncg_lower_push(out, c);
                    }
                    ncg_lower_push(out, (NcgInst){ .op = NCG_OP_JMP_REL, .label_id = lab_done });
                    ncg_lower_push(out, ncg_inst_label(lab_hi));
                    {
                        NcgInst sh; memset(&sh,0,sizeof(sh));
                        sh.op = NCG_OP_SHR_RI; sh.dst = tr_ret(); sh.imm = 1;
                        ncg_lower_push(out, sh);
                    }
                    {
                        NcgInst c; memset(&c,0,sizeof(c));
                        c.op = NCG_OP_CVTSI2SS; c.dst = (NcgReg)0; c.src = tr_ret();
                        ncg_lower_push(out, c);
                    }
                    {
                        NcgInst a; memset(&a,0,sizeof(a));
                        a.op = NCG_OP_ADDSS; a.dst = (NcgReg)0; a.src = (NcgReg)0;
                        ncg_lower_push(out, a);
                    }
                    ncg_lower_push(out, ncg_inst_label(lab_done));
                } else {
                    NcgInst c; memset(&c,0,sizeof(c));
                    c.op = NCG_OP_CVTSI2SS; c.dst = (NcgReg)0; c.src = tr_ret();
                    ncg_lower_push(out, c);
                }
                {
                    NcgInst mx; memset(&mx,0,sizeof(mx));
                    mx.op = NCG_OP_MOVD_RX; mx.dst = tr_ret(); mx.src = (NcgReg)0;
                    ncg_lower_push(out, mx);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            case IR_F2I: {
                emit_load_vreg(out, tr_ret(), in->a);
                {
                    NcgInst m0; memset(&m0,0,sizeof(m0));
                    m0.op = NCG_OP_MOVD_XR; m0.dst = (NcgReg)0; m0.src = tr_ret();
                    ncg_lower_push(out, m0);
                }
                {
                    NcgInst c; memset(&c,0,sizeof(c));
                    c.op = NCG_OP_CVTTSS2SI; c.dst = tr_ret(); c.src = (NcgReg)0;
                    ncg_lower_push(out, c);
                }
                emit_store_vreg(out, in->dst, tr_ret());
                break;
            }
            default:
                fprintf(stderr, "ncg: unsupported IR op %d\n", (int)in->op);
                out->error++;
                break;
        }
    }

    
    int has_ret = 0;
    for (int i = 0; i < fn->inst_count; i++)
        if (fn->insts[i].op == IR_RET) has_ret = 1;
    if (!has_ret) {
        ncg_lower_push(out, ncg_inst_mov_ri(tr_ret(), 0));
        emit_epilogue(out);
    }

    free(label_map);
    return out->error ? -1 : 0;
}

int ncg_lower_module_to_object(Compiler *c, const IrModule *mod, NcgObject *obj) {
    if (!mod || !obj) return -1;
    ncg_object_init(obj);
    NcgContext ctx;
    ncg_codegen_init(&ctx);

    for (int fi = 0; fi < mod->func_count; fi++) {
        const IrFunc *fn = &mod->funcs[fi];
        NcgLowerResult lr;
        if (ncg_lower_func(c, mod, fn, &lr) != 0 && lr.inst_count == 0) {
            ncg_lower_result_free(&lr);
            return -1;
        }
        NcgBuf buf;
        ncg_buf_init(&buf);
        NcgPatchList patches;
        NcgExtList exts;
        size_t *loffs = NULL;
        int nlab = 0;
        //pre-declare generator BSS so relocs bind to real symbols, not UND
        int needs_gen = fn->is_gen;
        if (!needs_gen && fn->name) {
            for (int ii = 0; ii < lr.inst_count; ii++)
                if (lr.insts[ii].op == NCG_OP_COMMENT && lr.insts[ii].sym &&
                    strstr(lr.insts[ii].sym, "yield")) { needs_gen = 1; break; }
            //also if lower emitted gen_ symbols in LEA/MOV
            for (int ii = 0; ii < lr.inst_count; ii++) {
                const char *s = lr.insts[ii].sym;
                if (s && strncmp(s, "gen_", 4) == 0) { needs_gen = 1; break; }
            }
        }
        if (needs_gen && fn->name) {
            char stname[128], svname[128];
            snprintf(stname, sizeof stname, "gen_%s_state", fn->name);
            snprintf(svname, sizeof svname, "gen_%s_save", fn->name);
            size_t bss = obj->sections[NCG_SEC_BSS].buf.len;
            {
                char z[8] = {0};
                ncg_buf_bytes(&obj->sections[NCG_SEC_BSS].buf, z, 8);
            }
            ncg_object_add_symbol(obj, stname, NCG_SYM_GLOBAL, NCG_SEC_BSS, bss, 8);
            bss = obj->sections[NCG_SEC_BSS].buf.len;
            size_t save_bytes = (size_t)(fn->n_vregs > 0 ? fn->n_vregs : 1) * 8;
            if (save_bytes < 8) save_bytes = 8;
            {
                char *z = (char *)calloc(1, save_bytes);
                ncg_buf_bytes(&obj->sections[NCG_SEC_BSS].buf, z, save_bytes);
                free(z);
            }
            ncg_object_add_symbol(obj, svname, NCG_SYM_GLOBAL, NCG_SEC_BSS, bss, save_bytes);
        }
        if (ncg_codegen_emit_buf(&ctx, lr.insts, lr.inst_count, &buf, &patches, &exts, &loffs, &nlab) != 0) {
            ncg_buf_free(&buf);
            ncg_lower_result_free(&lr);
            free(loffs);
            return -1;
        }
        //rodata strings for this function
//string symbols emitted once below
                for (int si = 0; si < lr.str_ref_count; si++) {
            size_t roff = obj->sections[NCG_SEC_RODATA].buf.len;
            const char *bytes = lr.str_refs[si].bytes ? lr.str_refs[si].bytes : "";
            size_t blen = strlen(bytes);
            ncg_buf_bytes(&obj->sections[NCG_SEC_RODATA].buf, bytes, blen + 1);
            const char *nm = NULL;
            size_t ii = lr.str_refs[si].inst_index;
            if ((int)ii < lr.inst_count && lr.insts[ii].op == NCG_OP_LEA_RIP && lr.insts[ii].sym)
                nm = lr.insts[ii].sym;
            if (!nm) {
                static char tmp[64];
                snprintf(tmp, sizeof tmp, ".Lstr_%d_%d", fi, si);
                nm = tmp;
            }
            ncg_object_add_symbol(obj, nm, NCG_SYM_LOCAL, NCG_SEC_RODATA, roff, blen + 1);
        }
        size_t start = obj->sections[NCG_SEC_TEXT].buf.len;
        ncg_buf_bytes(&obj->sections[NCG_SEC_TEXT].buf, buf.data, buf.len);
        if (fn->name)
            ncg_object_add_symbol(obj, fn->name, NCG_SYM_GLOBAL, NCG_SEC_TEXT, start, buf.len);

        for (int ei = 0; ei < exts.count; ei++) {
            int si = -1;
            for (int s = 0; s < obj->symbol_count; s++) {
                if (obj->symbols[s].name && exts.items[ei].sym &&
                    strcmp(obj->symbols[s].name, exts.items[ei].sym) == 0) {
                    si = s; break;
                }
            }
            int kind = exts.items[ei].kind;
            int is_a64 = ncg_target_is_aarch64(ncg_target_current());
            int rtype = is_a64 ? 283 : 4; // CALL26 or R_X86_64_PLT32
            int64_t addend = is_a64 ? 0 : -4;
            if (kind == 1) { rtype = 283; addend = 0; }      // CALL26
            else if (kind == 2) { rtype = 282; addend = 0; } // JUMP26
            else if (kind == 3) { rtype = 275; addend = 0; } // ADR_PREL_PG_HI21
            else if (kind == 4) { rtype = 277; addend = 0; } // ADD_ABS_LO12_NC
            else if (kind == 5) { rtype = 2; addend = -4; }  // PC32
            else if (!is_a64 && si >= 0 && obj->symbols[si].sec == NCG_SEC_RODATA) {
                rtype = 2;
                addend = -4;
            } else if (is_a64 && si >= 0 && obj->symbols[si].sec == NCG_SEC_RODATA) {
                //string without kind should not happen; keep CALL26 unsafe - prefer ADRP kinds
                rtype = 275;
                addend = 0;
            }
            if (si < 0)
                si = ncg_object_add_symbol(obj, exts.items[ei].sym, NCG_SYM_EXTERN, NCG_SEC_TEXT, 0, 0);
            ncg_object_add_reloc(obj, start + exts.items[ei].at, NCG_SEC_TEXT, si, rtype, addend);
        }
        ncg_buf_free(&buf);
        ncg_patches_free(&patches);
        ncg_ext_free(&exts);
        free(loffs);
        if (lr.error) {
            fprintf(stderr, "ncg: lowering errors in function %s (%d)\n",
                    fn->name ? fn->name : "?", lr.error);
            ncg_lower_result_free(&lr);
            return -1;
        }
        ncg_lower_result_free(&lr);
    }
    return 0;
}
