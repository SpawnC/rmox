//lower_ops_mem.c
//load/store/lea/call/arg IR -> ncg
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "lower_priv.h"

int lower_ir_mem(Compiler *c, const IrModule *mod, const IrFunc *fn, NcgLowerResult *out,
                 const IrInst *in, int inst_idx, int *label_map, int label_map_n) {
    (void)c; (void)mod; (void)label_map; (void)label_map_n;
    switch (in->op) {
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
                emit_call(out, fn, inst_idx);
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

        default:
            return 0;
    }
    return 1;
}
