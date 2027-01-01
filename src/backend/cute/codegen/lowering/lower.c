//lower.c
//ir -> ncginst dispatch: arith, mem, float, control, generators.

//stack homes [fp - 8*(v+1)], sysv / aapcs64 calls, floats, bounds.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "lower_priv.h"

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
            default:
                if (lower_ir_mem(c, mod, fn, out, in, i, label_map, label_map_n))
                    break;
                if (lower_ir_float(out, in))
                    break;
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
