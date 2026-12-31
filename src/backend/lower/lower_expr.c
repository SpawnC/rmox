//lower_expr.c
//expression AST -> IR.
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

int lower_expr(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    if (!node) {
        int r = new_vreg(f);
        func_emit(f, IR_IMM, r, -1, -1, 0, NULL);
        return r;
    }


    {
        int64_t cv;
        if (const_eval(node, &cv)) {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, cv, NULL);
            return r;
        }
    }

    switch (node->kind) {
        case AST_INT_LIT: {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, node->as.int_val, NULL);
            return r;
        }
        case AST_CHAR_LIT: {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, (int64_t)(unsigned char)node->as.char_val, NULL);
            return r;
        }
        case AST_FLOAT_LIT: {
            int r = new_vreg(f);
            uint32_t bits = float_bits_from_f64(node->as.float_val);
            func_emit(f, IR_FIMM, r, -1, -1, (int64_t)(uint64_t)bits, NULL);
            return r;
        }
        case AST_BOOL_LIT: {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, node->as.bool_val ? 1 : 0, NULL);
            return r;
        }
        case AST_NULL: {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, 0, NULL);
            return r;
        }
        case AST_STRING_LIT: {
            int sid = mod_string(m, node->as.str_val ? node->as.str_val : "");
            int r = new_vreg(f);
            func_emit(f, IR_LEA_STR, r, -1, -1, sid, NULL);
            return r;
        }
        case AST_IDENT: {
            int64_t ev = 0;
            if (node->as.name && enum_const_find(node->as.name, &ev)) {
                int r = new_vreg(f);
                func_emit(f, IR_IMM, r, -1, -1, ev, NULL);
                return r;
            }
            //bare top-level function name as value -> address; variables stay locals
            if (node->type && node->type->kind == TYPE_FUNC && node->as.name &&
                is_user_func(node->as.name)) {
                int r = new_vreg(f);
                func_emit(f, IR_LEA_FUNC, r, -1, -1, 0, node->as.name);
                return r;
            }
            return local_get(f, node->as.name);
        }
        case AST_SIZEOF: {
            long long sz = 8;
            Type *t = NULL;
            if (node->as.binary.left && node->as.binary.left->type)
                t = node->as.binary.left->type;
            else
                t = node->type;
            if (t) {
                switch (t->kind) {
                    case TYPE_CHAR: case TYPE_BOOL: sz = 1; break;
                    case TYPE_INT: {
                        int w = t->width > 0 ? t->width : 64;
                        sz = (w + 7) / 8;
                        break;
                    }
                    case TYPE_FLOAT: sz = 4; break;
                    case TYPE_STRUCT:
                        sz = t->field_count > 0 ? (long long)t->field_count * 8 : 8;
                        break;
                    default: sz = 8; break;
                }
            }
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, sz, NULL);
            return r;
        }
        case AST_MEMBER: {
            AstNode *sp = struct_pointer_of(node->as.access.object);
            if (sp && node->as.access.field_index >= 0) {
                int addr = lower_addr(c, m, f, node);
                int r = new_vreg(f);
                func_emit(f, IR_LOAD, r, addr, 0, 0, NULL);
                return r;
            }
            if (node->as.access.object && node->as.access.object->kind == AST_INDEX &&
                node->as.access.object->as.access.index &&
                node->as.access.object->as.access.index->kind != AST_INT_LIT) {
                diag_error(c, node, "r3", "variable index into an array of structs is not supported yet");
                return new_vreg(f);
            }

            //a[i].field for constant i - key "name[i].field"

            if (node->as.access.object && node->as.access.object->kind == AST_INDEX &&
                node->as.access.member &&
                node->as.access.object->as.access.object &&
                node->as.access.object->as.access.object->kind == AST_IDENT &&
                node->as.access.object->as.access.index &&
                node->as.access.object->as.access.index->kind == AST_INT_LIT) {
                const char *an = node->as.access.object->as.access.object->as.name;
                long long idx = node->as.access.object->as.access.index->as.int_val;
                char key[128];
                snprintf(key, sizeof key, "%s[%lld].%s", an, idx, node->as.access.member);
                //field_lookup uses var.field - use var = "a[i]", field = name

                char vname[96];
                snprintf(vname, sizeof vname, "%s[%lld]", an, idx);
                int fr = field_lookup(vname, node->as.access.member);
                if (fr >= 0) return fr;
                fr = new_vreg(f);
                field_bind(vname, node->as.access.member, fr);
                func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                return fr;
            }
                        //mk().y - member of call result
            if (node->as.access.object && node->as.access.object->kind == AST_CALL &&
                node->as.access.member) {
                AstNode *call = node->as.access.object;
                const char *cn = (call->as.call.callee && call->as.call.callee->kind == AST_IDENT)
                    ? call->as.call.callee->as.name : NULL;
                int n = call->as.call.arg_count;
                int margs[32];
                int mn = n < 32 ? n : 32;
                for (int ai = 0; ai < mn; ai++)
                    margs[ai] = lower_expr(c, m, f, call->as.call.args[ai]);
                for (int ai = 0; ai < mn; ai++)
                    func_emit(f, IR_ARG, -1, margs[ai], -1, ai, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, mn, cn ? cn : "unknown");
                static int tmp_id = 0;
                char tname[64];
                snprintf(tname, sizeof tname, "$ret%d", tmp_id++);
                Type *ct = call->type;
                const char *type_name = (ct && ct->kind == TYPE_STRUCT && ct->name) ? ct->name : NULL;
                if (!type_name && cn) {
                                        //try return type from rf
                }
                ensure_struct_fields(f, tname, type_name);
                int ti = type_name ? type_layout_find(type_name) : -1;
                int nf = ti >= 0 ? tl_nfields[ti] : rf_lookup(cn);
                if (nf < 1) nf = 2;
                if (ti >= 0 && tl_nfields[ti] > 0) {
                    int f0 = field_lookup(tname, tl_fields[ti][0]);
                    if (f0 >= 0) func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                    if (tl_nfields[ti] > 1) {
                        int f1 = field_lookup(tname, tl_fields[ti][1]);
                        if (f1 >= 0)
                            func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
                    }
                                        //fields 2+ from __rmox_sret
                    for (int fi = 2; fi < tl_nfields[ti]; fi++) {
                        int fr = field_lookup(tname, tl_fields[ti][fi]);
                        if (fr < 0) continue;
                        int addr = new_vreg(f);
                        func_emit(f, IR_LEA_STR, addr, -1, -1, 0, "__rmox_sret"); //abuse - need LEA label
                                                //load [__rmox_sret + fi*8]
                        func_emit(f, IR_COMMENT, fr, -1, -1, fi, "__load_sret");
                    }
                    int want = field_lookup(tname, node->as.access.member);
                    if (want >= 0) return want;
                }
                return dst;
            }
            if (node->as.access.object && node->as.access.object->kind == AST_IDENT &&
                node->as.access.member) {
                const char *vname = node->as.access.object->as.name;
                                //nested: a.b where a is already known - try "b" then skip
                int fr = field_lookup(vname, node->as.access.member);
                if (fr >= 0) return fr;

                fr = new_vreg(f);
                field_bind(vname, node->as.access.member, fr);
                func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                return fr;
            }
                        //nested member: (obj.inner).field
            if (node->as.access.object && node->as.access.object->kind == AST_MEMBER &&
                node->as.access.member) {
                int base = lower_expr(c, m, f, node->as.access.object);
                (void)base;
                                //if object is IDENT.member, compound key
                AstNode *inner = node->as.access.object;
                if (inner->as.access.object && inner->as.access.object->kind == AST_IDENT &&
                    inner->as.access.member) {
                    char key[128];
                    snprintf(key, sizeof key, "%s.%s",
                             inner->as.access.member, node->as.access.member);
                    const char *vname = inner->as.access.object->as.name;
                    int fr = field_lookup(vname, key);
                    if (fr >= 0) return fr;
                    fr = new_vreg(f);
                    field_bind(vname, key, fr);
                    func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                    return fr;
                }
            }
            return lower_expr(c, m, f, node->as.access.object);
        }
        case AST_INDEX: {

            if (node->as.access.object && node->as.access.object->kind == AST_IDENT) {
                int base = 0, alen = 0;
                if (array_find(node->as.access.object->as.name, &base, &alen)) {
                    if (node->as.access.index && node->as.access.index->kind == AST_INT_LIT) {
                        long long idx = node->as.access.index->as.int_val;
                        if (idx < 0 || idx >= alen) {
                                                        //force runtime trap for const OOB
                            int idxv = new_vreg(f);
                            func_emit(f, IR_IMM, idxv, -1, -1, idx, NULL);
                            int dst = new_vreg(f);
                                                        //iR_LOAD with b=alen triggers bounds check in emit
                            func_emit(f, IR_LOAD, dst, idxv, alen, base, NULL);
                            return dst;
                        }
                        return base - (int)idx;
                    }
                    int idxv = lower_expr(c, m, f, node->as.access.index);
                    int dst = new_vreg(f);
                                        //a=index, b=len, imm=base slot - emit does bounds + load
                    func_emit(f, IR_LOAD, dst, idxv, alen, base, NULL);
                    return dst;
                }
            }

            {
                int ptr = lower_expr(c, m, f, node->as.access.object);
                int idxv = lower_expr(c, m, f, node->as.access.index);
                int scale = 8;
                int known_len = array_len_behind_ptr(node->as.access.object->type);
                if (known_len > 0)
                    (void)checked_elem_addr(f, ptr, idxv, known_len);
                Type *ot = node->as.access.object ? node->as.access.object->type : NULL;
                if (ot && (ot->kind == TYPE_STRING || ot->kind == TYPE_CHAR))
                    scale = 1;
                else if (ot && ot->kind == TYPE_PTR && ot->base &&
                         (ot->base->kind == TYPE_CHAR || ot->base->kind == TYPE_STRING))
                    scale = 1;
                else if (ot && ot->kind == TYPE_PTR && ot->base &&
                         ot->base->kind == TYPE_ARRAY && ot->base->base &&
                         ot->base->base->kind == TYPE_CHAR)
                    scale = 1;
                else if (ot && ot->kind == TYPE_ARRAY && ot->base &&
                         ot->base->kind == TYPE_CHAR)
                    scale = 1;
                //string / c-string: runtime bounds via strlen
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
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, sc, -1, -1, scale, NULL);
                func_emit(f, IR_MUL, off, idxv, sc, 0, NULL);
                func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                if (scale == 1) {
                    func_emit(f, IR_LOAD, dst, addr, 0, 0, "byte");
                } else {
                    func_emit(f, IR_LOAD, dst, addr, 0, 0, NULL);
                }
                return dst;
            }
        }
        case AST_BINARY:
            return lower_expr_binop(c, m, f, node);

        case AST_DEREF: {

            AstNode *p = node->as.access.object;
            int ptr = lower_expr(c, m, f, p);
            int r = new_vreg(f);
            func_emit(f, IR_LOAD, r, ptr, 0, 0, NULL);
            return r;
        }
        case AST_UNARY: {
            AstNode *operand = node->as.binary.left ? node->as.binary.left : node->as.binary.right;

            if (node->as.binary.op == TOK_AMP && operand) {
                if (operand->kind == AST_IDENT && operand->type &&
                    operand->type->kind == TYPE_FUNC && operand->as.name) {
                    int r = new_vreg(f);
                    func_emit(f, IR_LEA_FUNC, r, -1, -1, 0, operand->as.name);
                    return r;
                }
                int r = lower_addr(c, m, f, operand);
                if (r < 0) {
                    diag_error(c, node, "r3", "cannot take the address of this expression");
                    return new_vreg(f);
                }
                return r;
            }

            if ((node->as.binary.op == TOK_INC || node->as.binary.op == TOK_DEC) && operand) {
                int postfix = node->as.binary.left != NULL;
                int old = -1;
                LvalueSaves saves = {0};
                lvalue_stabilize(c, m, f, operand, &saves);
                if (postfix) {
                    int cur = lower_expr(c, m, f, operand);
                    old = new_vreg(f);
                    func_emit(f, IR_COPY, old, cur, -1, 0, NULL);
                }
                Type int_t = {0};
                int_t.kind = TYPE_INT;
                AstNode one = {0}, as = {0};
                one.kind = AST_INT_LIT;
                one.as.int_val = 1;
                one.type = &int_t;
                as.kind = AST_ASSIGN;
                as.line = node->line;
                as.col = node->col;
                as.type = operand->type;
                as.as.assign.target = operand;
                as.as.assign.value = &one;
                as.as.assign.op = node->as.binary.op == TOK_INC ? TOK_PLUS_EQ : TOK_MINUS_EQ;
                int res = lower_expr(c, m, f, &as);
                lvalue_restore(&saves);
                return postfix ? old : res;
            }

            if (node->as.binary.op == TOK_STAR && operand) {
                int ptr = lower_expr(c, m, f, operand);
                int r = new_vreg(f);
                func_emit(f, IR_LOAD, r, ptr, 0, 0, NULL);
                return r;
            }

            if (operand && operand->kind == AST_INT_LIT) {
                int64_t v = operand->as.int_val;
                if (node->as.binary.op == TOK_MINUS) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, -v, NULL);
                    return dst;
                }
                if (node->as.binary.op == TOK_NOT || node->as.binary.op == TOK_BANG) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, v ? 0 : 1, NULL);
                    return dst;
                }
            }
            if (operand && operand->kind == AST_FLOAT_LIT && node->as.binary.op == TOK_MINUS) {
                int dst = new_vreg(f);
                uint32_t bits = float_bits_from_f64(-operand->as.float_val);
                func_emit(f, IR_FIMM, dst, -1, -1, (int64_t)(uint64_t)bits, NULL);
                return dst;
            }
            int src = lower_expr(c, m, f, operand);
            int dst = new_vreg(f);
            if (node->as.binary.op == TOK_MINUS) {
                Type *ot = operand ? operand->type : NULL;
                if ((ot && (ot->kind == TYPE_FLOAT || ot->kind == TYPE_DOUBLE)) ||
                    (node->type && (node->type->kind == TYPE_FLOAT || node->type->kind == TYPE_DOUBLE)))
                    func_emit(f, IR_FNEG, dst, src, -1, 0, NULL);
                else
                    func_emit(f, IR_NEG, dst, src, -1, 0, NULL);
            } else if (node->as.binary.op == TOK_TILDE) {
                func_emit(f, IR_BNOT, dst, src, -1, 0, NULL);
            } else if (node->as.binary.op == TOK_NOT || node->as.binary.op == TOK_BANG) {
                func_emit(f, IR_NOT, dst, src, -1, 0, NULL);
            } else if (node->as.binary.op == TOK_BANG_BANG) {

                int ok = new_label();
                func_emit(f, IR_COPY, dst, src, -1, 0, NULL);
                func_emit(f, IR_JNZ, -1, dst, -1, ok, NULL);

                func_emit(f, IR_IMM, dst, -1, -1, 1, NULL);
                func_emit(f, IR_CALL, dst, -1, -1, 0, "__rmox_exit");
                func_emit(f, IR_LABEL, -1, -1, -1, ok, NULL);
            } else {
                func_emit(f, IR_COPY, dst, src, -1, 0, NULL);
            }
            return dst;
        }
        case AST_CALL:
            return lower_expr_call(c, m, f, node);

        case AST_OR_HANDLER: {
            int ok = new_label();
            int end = new_label();
            int dst = new_vreg(f);
            int v = lower_expr(c, m, f, node->as.binary.left);
            func_emit(f, IR_COPY, dst, v, -1, 0, NULL);
            func_emit(f, IR_JNZ, -1, v, -1, ok, NULL);
            if (node->as.binary.right)
                lower_stmt(c, m, f, node->as.binary.right);
            func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
            func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, ok, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
            return dst;
        }
        case AST_AWAIT: {

            func_emit(f, IR_COMMENT, -1, -1, -1, 0, "await");
            int h = -1;
            if (node->as.ret_expr)
                h = lower_expr(c, m, f, node->as.ret_expr);
            else {
                h = new_vreg(f);
                func_emit(f, IR_IMM, h, -1, -1, 0, NULL);
            }
            func_emit(f, IR_ARG, -1, h, -1, 0, NULL);
            int dst = new_vreg(f);
            func_emit(f, IR_CALL, dst, -1, -1, 1, "__rmox_await");
            return dst;
        }
        case AST_SPAWN: {
            //real async: fork child, parent gets handle, await waits via wait4

            func_emit(f, IR_COMMENT, -1, -1, -1, 0, "spawn");
            AstNode *e = node->as.ret_expr;
            int handle = new_vreg(f);
            if (e) {
                int slot = new_vreg(f);
                func_emit(f, IR_CALL, slot, -1, -1, 0, "__rmox_task_reserve");
                int pid = new_vreg(f);
                func_emit(f, IR_CALL, pid, -1, -1, 0, "__rmox_fork");
                int is_child = new_label();
                int done = new_label();
                func_emit(f, IR_JZ, -1, pid, -1, is_child, NULL);
                //parent

                func_emit(f, IR_ARG, -1, slot, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, pid, -1, 1, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 2, "__rmox_task_set_pid");
                func_emit(f, IR_COPY, handle, slot, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, done, NULL);
                //child: evaluate expression, store result, exit

                func_emit(f, IR_LABEL, -1, -1, -1, is_child, NULL);
                int rv = lower_expr(c, m, f, e);
                //write full int64 into shared slot, then exit 0
                func_emit(f, IR_ARG, -1, slot, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, rv, -1, 1, NULL);
                {
                    int z = new_vreg(f);
                    func_emit(f, IR_CALL, z, -1, -1, 2, "__rmox_task_exit");
                }
                func_emit(f, IR_LABEL, -1, -1, -1, done, NULL);
            } else {
                func_emit(f, IR_IMM, handle, -1, -1, 0, NULL);
            }
            return handle;
        }
        case AST_ASSIGN: {
            if (node->as.assign.op == TOK_EQ)
                return lower_assign(c, m, f, node);
            //x op= y reads and writes x, so its side effects must run only once
            LvalueSaves saves = {0};
            lvalue_stabilize(c, m, f, node->as.assign.target, &saves);
            int res = lower_assign(c, m, f, node);
            lvalue_restore(&saves);
            return res;
        }
        default: {
            //unhandled expr kinds used to silently become 0 and hide bugs
            if (c) {
                c->error_count++;
                c->had_error = true;
            }
            fprintf(stderr, "rmoxc: internal: unhandled expression kind %d in IR lower\n",
                    node ? (int)node->kind : -1);
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, 0, NULL);
            return r;
        }
    }
} 
