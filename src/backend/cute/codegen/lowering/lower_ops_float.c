//lower_ops_float.c
//float and int<->float IR -> ncg
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "lower_priv.h"

int lower_ir_float(NcgLowerResult *out, const IrInst *in) {
    switch (in->op) {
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
            return 0;
    }
    return 1;
}
