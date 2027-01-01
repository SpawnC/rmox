//lower_assign.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int lower_assign(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    int val = lower_expr(c, m, f, node->as.assign.value);
    AstNode *tgt = node->as.assign.target;
    Type *tt = tgt ? tgt->type : NULL;
    Type *vt = node->as.assign.value ? node->as.assign.value->type : NULL;
    TokenType aop = node->as.assign.op;
    if (aop != TOK_EQ && tgt) {
        //load current value, apply the operator, then do a plain store
        int cur = lower_expr(c, m, f, tgt);
        int dst = new_vreg(f);
        if (aop == TOK_PLUS_EQ && tt && tt->kind == TYPE_STRING) {
            func_emit(f, IR_ARG, -1, cur, -1, 0, NULL);
            func_emit(f, IR_ARG, -1, val, -1, 1, NULL);
            func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
        } else {
            int uf = is_float_type(tt) || is_float_type(vt);
            if (uf) {
                Type ft = {0};
                ft.kind = TYPE_FLOAT;
                cur = coerce_value(f, cur, &ft, tt);
                val = coerce_value(f, val, &ft, vt);
                vt = &ft;
                dst = new_vreg(f);
            }
            IrOp iop = uf ? IR_FADD : IR_ADD;
            if (aop == TOK_MINUS_EQ) iop = uf ? IR_FSUB : IR_SUB;
            else if (aop == TOK_STAR_EQ) iop = uf ? IR_FMUL : IR_MUL;
            else if (aop == TOK_SLASH_EQ) iop = uf ? IR_FDIV : IR_DIV;
            else if (aop == TOK_PERCENT_EQ) iop = IR_MOD;
            else if (aop == TOK_LSHIFT_EQ) iop = IR_SHL;
            else if (aop == TOK_RSHIFT_EQ) iop = IR_SHR;
            else if (aop == TOK_AMP_EQ) iop = IR_BAND;
            else if (aop == TOK_PIPE_EQ) iop = IR_BOR;
            else if (aop == TOK_CARET_EQ) iop = IR_BXOR;
            {
            int un = (tt && tt->kind == TYPE_INT && tt->is_unsigned) ? 1 : 0;
            int need_u = (iop == IR_DIV || iop == IR_MOD || iop == IR_SHR);
            func_emit(f, iop, dst, cur, val, need_u ? un : 0, NULL);
            }
        }
        val = dst;
    }
    val = coerce_value(f, val, tt, vt);
    if (tgt && tgt->kind == AST_IDENT) {
        TokenType op = TOK_EQ;
        //struct copy: p = q or p = {..}

        if (op == TOK_EQ) {
            const char *tn = NULL;
            if (tt && tt->kind == TYPE_STRUCT && tt->name) tn = tt->name;
            int ti = tn ? type_layout_find(tn) : -1;
            if (ti >= 0 && tl_nfields[ti] > 0) {
                ensure_struct_fields(f, tgt->as.name, tn);
                AstNode *rhs = node->as.assign.value;
                if (rhs && rhs->kind == AST_IDENT && rhs->as.name) {
                    ensure_struct_fields(f, rhs->as.name, tn);
                    for (int i = 0; i < tl_nfields[ti]; i++) {
                        int dstf = field_lookup(tgt->as.name, tl_fields[ti][i]);
                        int srcf = field_lookup(rhs->as.name, tl_fields[ti][i]);
                        if (dstf >= 0 && srcf >= 0)
                            func_emit(f, IR_COPY, dstf, srcf, -1, 0, NULL);
                    }
                    return field_lookup(tgt->as.name, tl_fields[ti][0]);
                }
                if (rhs && rhs->kind == AST_STRUCT_LIT) {
                    for (int i = 0; i < tl_nfields[ti]; i++) {
                        int dstf = field_lookup(tgt->as.name, tl_fields[ti][i]);
                        if (dstf < 0) continue;
                        if (i < rhs->as.block.stmt_count && rhs->as.block.stmts[i]) {
                            int v = lower_expr(c, m, f, rhs->as.block.stmts[i]);
                            func_emit(f, IR_COPY, dstf, v, -1, 0, NULL);
                        } else {
                            func_emit(f, IR_IMM, dstf, -1, -1, 0, NULL);
                        }
                    }
                    return field_lookup(tgt->as.name, tl_fields[ti][0]);
                }
                //call result already lowered to val - only first field; try sret

                if (rhs && rhs->kind == AST_CALL) {
                    //val is field 0 of the call just made; fetch the rest
                    func_emit(f, IR_COPY, field_lookup(tgt->as.name, tl_fields[ti][0]), val, -1, 0, NULL);
                    if (tl_nfields[ti] > 1)
                        func_emit(f, IR_COMMENT, field_lookup(tgt->as.name, tl_fields[ti][1]),
                                  -1, -1, 1, "__capture_rdx");
                    for (int i = 2; i < tl_nfields[ti]; i++)
                        func_emit(f, IR_COMMENT, field_lookup(tgt->as.name, tl_fields[ti][i]),
                                  -1, -1, i, "__load_sret");
                    return val;
                }
            }
        }
        int lr = local_get(f, tgt->as.name);
        if (op != TOK_EQ) {
            int cur = lr;
            //managed strings: s += t
            if (op == TOK_PLUS_EQ && tt && tt->kind == TYPE_STRING) {
                func_emit(f, IR_ARG, -1, cur, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, val, -1, 1, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
                func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
                return lr;
            }
            int dst = new_vreg(f);
            int use_f = tt && (tt->kind == TYPE_FLOAT || tt->kind == TYPE_DOUBLE);
            IrOp iop = use_f ? IR_FADD : IR_ADD;
            if (op == TOK_MINUS_EQ) iop = use_f ? IR_FSUB : IR_SUB;
            else if (op == TOK_STAR_EQ) iop = use_f ? IR_FMUL : IR_MUL;
            else if (op == TOK_SLASH_EQ) iop = use_f ? IR_FDIV : IR_DIV;
            else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
            else if (op == TOK_LSHIFT_EQ) iop = IR_SHL;
            else if (op == TOK_RSHIFT_EQ) iop = IR_SHR;
            else if (op == TOK_AMP_EQ) iop = IR_BAND;
            else if (op == TOK_PIPE_EQ) iop = IR_BOR;
            else if (op == TOK_CARET_EQ) iop = IR_BXOR;
            {
            int un = (tt && tt->kind == TYPE_INT && tt->is_unsigned) ? 1 : 0;
            int need_u = (iop == IR_DIV || iop == IR_MOD || iop == IR_SHR);
            func_emit(f, iop, dst, cur, val, need_u ? un : 0, NULL);
            }
            func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
            return lr;
        }
        func_emit(f, IR_COPY, lr, val, -1, 0, NULL);
        {
            const char *pt = ptr_target_lookup(val);
            if (pt) ptr_target_bind(lr, pt);
        }
        return lr;
    }

    if (tgt && (tgt->kind == AST_DEREF ||
                (tgt->kind == AST_UNARY && tgt->as.binary.op == TOK_STAR))) {
        AstNode *pnode = (tgt->kind == AST_DEREF)
            ? tgt->as.access.object
            : (tgt->as.binary.left ? tgt->as.binary.left : tgt->as.binary.right);
        int ptr = lower_expr(c, m, f, pnode);
        Type *st = tgt->type;
        AstNode *rhs = node->as.assign.value;
        int ti = (st && st->kind == TYPE_STRUCT && st->name) ? type_layout_find(st->name) : -1;
        if (ti >= 0 && rhs) {
            int src[MAX_TYPE_FIELDS];
            int nf = tl_nfields[ti];
            if (rhs->kind == AST_IDENT) {
                ensure_struct_fields(f, rhs->as.name, st->name);
                for (int k = 0; k < nf; k++)
                    src[k] = field_lookup(rhs->as.name, tl_fields[ti][k]);
            } else if (rhs->kind == AST_STRUCT_LIT) {
                for (int k = 0; k < nf; k++)
                    src[k] = lower_expr(c, m, f, k < rhs->as.block.stmt_count ? rhs->as.block.stmts[k] : NULL);
            } else {
                diag_error(c, node, "r3", "this struct assignment through a pointer is not supported yet");
                return val;
            }
            for (int k = 0; k < nf; k++)
                func_emit(f, IR_STORE, -1, ptr_offset(f, ptr, k * 8), src[k], 0, strndup_own("ptr", 3));
            return val;
        }
        func_emit(f, IR_STORE, -1, ptr, val, 0, strndup_own("ptr", 3));
        return val;
    }

    if (tgt && tgt->kind == AST_INDEX &&
        !(tgt->as.access.object && tgt->as.access.object->kind == AST_IDENT &&
          array_find(tgt->as.access.object->as.name, NULL, NULL))) {
        int ptr = lower_expr(c, m, f, tgt->as.access.object);
        int idxv = lower_expr(c, m, f, tgt->as.access.index);
        int known_len = array_len_behind_ptr(tgt->as.access.object->type);
        if (known_len > 0)
            (void)checked_elem_addr(f, ptr, idxv, known_len);
        Type *ot = tgt->as.access.object ? tgt->as.access.object->type : NULL;
        int scale = 8;
        if (ot && (ot->kind == TYPE_STRING || ot->kind == TYPE_CHAR))
            scale = 1;
        else if (ot && ot->kind == TYPE_PTR && ot->base &&
                 (ot->base->kind == TYPE_CHAR || ot->base->kind == TYPE_STRING))
            scale = 1;
        if (scale == 1 && known_len <= 0) {
            int lenv = new_vreg(f);
            func_emit(f, IR_ARG, -1, ptr, -1, 0, NULL);
            func_emit(f, IR_CALL, lenv, -1, -1, 1, "strlen");
            int z = new_vreg(f), lo = new_vreg(f), hi = new_vreg(f);
            int bad = new_label(), ok = new_label();
            func_emit(f, IR_IMM, z, -1, -1, 0, NULL);
            func_emit(f, IR_CMPGE, lo, idxv, z, 0, NULL);
            func_emit(f, IR_JZ, -1, lo, -1, bad, NULL);
            func_emit(f, IR_CMPLT, hi, idxv, lenv, 0, NULL);
            func_emit(f, IR_JNZ, -1, hi, -1, ok, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, bad, NULL);
            func_emit(f, IR_CALL, -1, -1, -1, 0, "__rmox_bounds");
            func_emit(f, IR_LABEL, -1, -1, -1, ok, NULL);
        }
        int sc = new_vreg(f);
        int off = new_vreg(f);
        int addr = new_vreg(f);
        func_emit(f, IR_IMM, sc, -1, -1, scale, NULL);
        func_emit(f, IR_MUL, off, idxv, sc, 0, NULL);
        func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
        func_emit(f, IR_STORE, -1, addr, val, 0, strndup_own("ptr", 3));
        return val;
    }
    //a[i].field = val

    if (tgt && tgt->kind == AST_MEMBER &&
        tgt->as.access.object && tgt->as.access.object->kind == AST_INDEX &&
        tgt->as.access.member &&
        tgt->as.access.object->as.access.object &&
        tgt->as.access.object->as.access.object->kind == AST_IDENT &&
        tgt->as.access.object->as.access.index &&
        tgt->as.access.object->as.access.index->kind == AST_INT_LIT) {
        const char *an = tgt->as.access.object->as.access.object->as.name;
        long long idx = tgt->as.access.object->as.access.index->as.int_val;
        char vname[96];
        snprintf(vname, sizeof vname, "%s[%lld]", an, idx);
        int fr = field_lookup(vname, tgt->as.access.member);
        if (fr < 0) {
            fr = new_vreg(f);
            field_bind(vname, tgt->as.access.member, fr);
        }
        func_emit(f, IR_COPY, fr, val, -1, 0, NULL);
        return fr;
    }
    if (tgt && tgt->kind == AST_MEMBER && struct_pointer_of(tgt->as.access.object) &&
        tgt->as.access.field_index >= 0) {
        func_emit(f, IR_STORE, -1, lower_addr(c, m, f, tgt), val, 0, strndup_own("ptr", 3));
        return val;
    }
    //obj.inner.field = val
    if (tgt && tgt->kind == AST_MEMBER && tgt->as.access.object &&
        tgt->as.access.object->kind == AST_MEMBER) {
        AstNode *in = tgt->as.access.object;
        int fr = -1;
        if (in->as.access.object && in->as.access.object->kind == AST_IDENT) {
            char key[128];
            snprintf(key, sizeof key, "%s.%s", in->as.access.member, tgt->as.access.member);
            fr = field_lookup(in->as.access.object->as.name, key);
        }
        if (fr < 0)
            diag_error(c, node, "r3", "assignment to this nested field is not supported yet");
        else
            func_emit(f, IR_COPY, fr, val, -1, 0, NULL);
        return val;
    }
    if (tgt && tgt->kind == AST_MEMBER && tgt->as.access.object &&
        tgt->as.access.object->kind == AST_INDEX && tgt->as.access.object->as.access.index &&
        tgt->as.access.object->as.access.index->kind != AST_INT_LIT) {
        diag_error(c, node, "r3", "variable index into an array of structs is not supported yet");
        return val;
    }
    if (tgt && tgt->kind == AST_MEMBER &&
        tgt->as.access.object && tgt->as.access.object->kind == AST_IDENT &&
        tgt->as.access.member) {
        const char *vname = tgt->as.access.object->as.name;
        int fr = field_lookup(vname, tgt->as.access.member);
        if (fr < 0) {
            fr = new_vreg(f);
            field_bind(vname, tgt->as.access.member, fr);
            func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
        }
        TokenType op = TOK_EQ;
        if (op != TOK_EQ) {
            int dst = new_vreg(f);
            IrOp iop = IR_ADD;
            if (op == TOK_MINUS_EQ) iop = IR_SUB;
            else if (op == TOK_STAR_EQ) iop = IR_MUL;
            else if (op == TOK_SLASH_EQ) iop = IR_DIV;
            else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
            else if (op == TOK_LSHIFT_EQ) iop = IR_SHL;
            else if (op == TOK_RSHIFT_EQ) iop = IR_SHR;
            else if (op == TOK_AMP_EQ) iop = IR_BAND;
            else if (op == TOK_PIPE_EQ) iop = IR_BOR;
            else if (op == TOK_CARET_EQ) iop = IR_BXOR;
            func_emit(f, iop, dst, fr, val, 0, NULL);
            func_emit(f, IR_COPY, fr, dst, -1, 0, NULL);
            return fr;
        }
        func_emit(f, IR_COPY, fr, val, -1, 0, NULL);
        return fr;
    }

    if (tgt && tgt->kind == AST_INDEX &&
        tgt->as.access.object && tgt->as.access.object->kind == AST_IDENT) {
        int base = 0, alen = 0;
        if (array_find(tgt->as.access.object->as.name, &base, &alen)) {
            if (tgt->as.access.index && tgt->as.access.index->kind == AST_INT_LIT) {
                long long idx = tgt->as.access.index->as.int_val;
                if (idx >= 0 && idx < alen) {
                    int slot = base - (int)idx;
                    func_emit(f, IR_COPY, slot, val, -1, 0, NULL);
                    return slot;
                }
            }
            int idxv = lower_expr(c, m, f, tgt->as.access.index);
                                //sTORE with name=alen string, imm=base -> bounds in emit
            char alen_buf[32];
            snprintf(alen_buf, sizeof alen_buf, "%d", alen);
            func_emit(f, IR_STORE, -1, idxv, val, base, strndup_own(alen_buf, strlen(alen_buf)));
            return val;
        }
    }
    return val;
}
