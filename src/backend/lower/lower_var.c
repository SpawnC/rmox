//lower_var.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void lower_var_decl(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    if (!node) return;
            //top-level const int is compile-time only (no function frame)
            if (!f) {
                if (node->kind == AST_CONST_DECL &&
                    node->as.var_decl.init &&
                    node->as.var_decl.init->kind == AST_INT_LIT)
                    return;
                return;
            }
            const char *type_name = NULL;
            if (node->as.var_decl.decl_type && node->as.var_decl.decl_type->name)
                type_name = node->as.var_decl.decl_type->name;
            else if (node->as.var_decl.decl_type && node->as.var_decl.decl_type->kind == TYPE_STRUCT)
                type_name = node->as.var_decl.decl_type->name;


            if (node->as.var_decl.decl_type &&
                node->as.var_decl.decl_type->kind == TYPE_ARRAY &&
                node->as.var_decl.decl_type->array_size > 0 &&
                node->as.var_decl.name) {
                int n = node->as.var_decl.decl_type->array_size;
                Type *elem_t = node->as.var_decl.decl_type->base;
                int is_struct_elem = elem_t && elem_t->kind == TYPE_STRUCT;
                const char *elem_tn = (is_struct_elem && elem_t->name) ? elem_t->name : NULL;
                if (is_struct_elem && elem_tn) {
                    int ti = type_layout_find(elem_tn);
                    if (ti < 0 && elem_t->field_count > 0) {
                        char *names[MAX_TYPE_FIELDS];
                        int nf = elem_t->field_count < MAX_TYPE_FIELDS ? elem_t->field_count : MAX_TYPE_FIELDS;
                        for (int j = 0; j < nf; j++)
                            names[j] = (char *)(elem_t->fields[j].name ? elem_t->fields[j].name : "f");
                        type_layout_add(elem_tn, names, nf);
                        ti = type_layout_find(elem_tn);
                    }
                    for (int i = 0; i < n; i++) {
                        char vname[96];
                        snprintf(vname, sizeof vname, "%s[%d]", node->as.var_decl.name, i);
                        ensure_struct_fields(f, vname, elem_tn);
                    }
                    if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                        AstNode *lit = node->as.var_decl.init;
                        int cnt = lit->as.block.stmt_count < n ? lit->as.block.stmt_count : n;
                        for (int i = 0; i < cnt; i++) {
                            char vname[96];
                            snprintf(vname, sizeof vname, "%s[%d]", node->as.var_decl.name, i);
                            AstNode *elem = lit->as.block.stmts[i];
                            if (elem && elem->kind == AST_STRUCT_LIT && ti >= 0) {
                                for (int j = 0; j < tl_nfields[ti]; j++) {
                                    int fr = field_lookup(vname, tl_fields[ti][j]);
                                    if (fr < 0) continue;
                                    if (j < elem->as.block.stmt_count && elem->as.block.stmts[j]) {
                                        int v = lower_expr(c, m, f, elem->as.block.stmts[j]);
                                        func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                                    }
                                }
                            }
                        }
                    }
                    return;
                }
                array_bind(f, node->as.var_decl.name, n);

                if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                    int base = 0, alen = 0;
                    if (array_find(node->as.var_decl.name, &base, &alen)) {
                        AstNode *lit = node->as.var_decl.init;
                        int cnt = lit->as.block.stmt_count < alen ? lit->as.block.stmt_count : alen;
                        for (int i = 0; i < cnt; i++) {
                            int v = lower_expr(c, m, f, lit->as.block.stmts[i]);
                            v = coerce_value(f, v, elem_t, lit->as.block.stmts[i]->type);
                            func_emit(f, IR_COPY, base - i, v, -1, 0, NULL);
                        }
                    }
                } else if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_IDENT) {
                    int base = 0, alen = 0, sb = 0, sl = 0;
                    if (array_find(node->as.var_decl.name, &base, &alen) &&
                        array_find(node->as.var_decl.init->as.name, &sb, &sl)) {
                        for (int i = 0; i < alen && i < sl; i++)
                            func_emit(f, IR_COPY, base - i, sb - i, -1, 0, NULL);
                    }
                }
                return;
            }

            if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                AstNode *lit = node->as.var_decl.init;
                int ti = type_layout_find(type_name);
                static const char *defs[] = {"x","y","z","a","b","c","d","e"};
                Type *st = node->as.var_decl.decl_type;
                if (ti >= 0)
                    ensure_struct_fields(f, node->as.var_decl.name, type_name);
                for (int i = 0; i < lit->as.block.stmt_count; i++) {
                    char fname[32];
                    if (ti >= 0 && i < tl_nfields[ti] && tl_fields[ti][i])
                        snprintf(fname, sizeof fname, "%s", tl_fields[ti][i]);
                    else if (i < 8)
                        snprintf(fname, sizeof fname, "%s", defs[i]);
                    else
                        snprintf(fname, sizeof fname, "f%d", i);
                    AstNode *elem = lit->as.block.stmts[i];
                                        //nested struct literal: { {1,2}, {3,4} } -> a.x, a.y
                    if (elem && elem->kind == AST_STRUCT_LIT) {
                        static const char *sdefs[] = {"x","y","z","w","a","b","c","d"};
                        Type *et = (st && st->fields && i < st->field_count) ? st->fields[i].type : NULL;
                        for (int j = 0; j < elem->as.block.stmt_count; j++) {
                            char key[128];
                            snprintf(key, sizeof key, "%s.%s", fname,
                                     j < 8 ? sdefs[j] : "f");
                            if (j >= 8) snprintf(key, sizeof key, "%s.f%d", fname, j);
                            if (et && et->fields && j < et->field_count)
                                snprintf(key, sizeof key, "%s.%s", fname, et->fields[j].name);
                            int fr = field_lookup(node->as.var_decl.name, key);
                            if (fr < 0) {
                                fr = new_vreg(f);
                                field_bind(node->as.var_decl.name, key, fr);
                            }
                            int v = lower_expr(c, m, f, elem->as.block.stmts[j]);
                            func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                        }
                        continue;
                    }
                    int fr = field_lookup(node->as.var_decl.name, fname);
                    if (fr < 0) {
                        fr = new_vreg(f);
                        field_bind(node->as.var_decl.name, fname, fr);
                    }
                    int v = lower_expr(c, m, f, elem);
                    if (st && st->fields && i < st->field_count)
                        v = coerce_value(f, v, st->fields[i].type, elem->type);
                    func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                }

                if (lit->as.block.stmt_count > 0) {
                    const char *first = (ti >= 0 && tl_nfields[ti] > 0) ? tl_fields[ti][0] : "x";
                    int fr = field_lookup(node->as.var_decl.name, first);
                    if (fr >= 0 && loc_count < MAX_IR_LOCALS) {
                        loc_names[loc_count] = strndup_own(node->as.var_decl.name, strlen(node->as.var_decl.name));
                        loc_regs[loc_count] = fr;
                        loc_count++;
                    }
                }
            } else if (type_name && type_layout_find(type_name) >= 0) {

                ensure_struct_fields(f, node->as.var_decl.name, type_name);
                if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_CALL) {
                    AstNode *call = node->as.var_decl.init;
                    const char *cn = (call->as.call.callee && call->as.call.callee->kind == AST_IDENT)
                        ? call->as.call.callee->as.name : NULL;
                    int n = call->as.call.arg_count;
                    int cargs[64];
                    int cnargs = 0;
                    for (int ai = 0; ai < n && cnargs < 64; ai++) {
                        AstNode *arg = call->as.call.args[ai];
                        Type *at = arg ? arg->type : NULL;
                        if (arg && arg->kind == AST_IDENT && arg->as.name &&
                            at && at->kind == TYPE_STRUCT && at->name) {
                            int ti = type_layout_find(at->name);
                            if (ti >= 0) {
                                ensure_struct_fields(f, arg->as.name, at->name);
                                for (int j = 0; j < tl_nfields[ti] && cnargs < 64; j++) {
                                    int fr = field_lookup(arg->as.name, tl_fields[ti][j]);
                                    if (fr < 0) fr = new_vreg(f);
                                    cargs[cnargs++] = fr;
                                }
                                continue;
                            }
                        }
                        if (arg && arg->kind == AST_STRUCT_LIT) {
                            int nf = arg->as.block.stmt_count;
                            if (at && at->kind == TYPE_STRUCT && at->name) {
                                int ti = type_layout_find(at->name);
                                if (ti >= 0) nf = tl_nfields[ti];
                            }
                            for (int j = 0; j < nf && cnargs < 64; j++) {
                                int fr = new_vreg(f);
                                if (j < arg->as.block.stmt_count && arg->as.block.stmts[j]) {
                                    int v = lower_expr(c, m, f, arg->as.block.stmts[j]);
                                    func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                                } else {
                                    func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                                }
                                cargs[cnargs++] = fr;
                            }
                            continue;
                        }
                        //array arg: pass each element vreg (pass-by-value)
                        if (arg && arg->kind == AST_IDENT) {
                            int abase = 0, alen = 0;
                            if (array_find(arg->as.name, &abase, &alen)) {
                                for (int j = 0; j < alen && cnargs < 64; j++)
                                    cargs[cnargs++] = abase - j;
                                continue;
                            }
                        }
                        cargs[cnargs++] = lower_expr(c, m, f, arg);
                    }
                    for (int ai = 0; ai < cnargs; ai++)
                        func_emit(f, IR_ARG, -1, cargs[ai], -1, ai, NULL);
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, cnargs, cn ? cn : "unknown");
                    ensure_struct_fields(f, node->as.var_decl.name, type_name);
                    int ti = type_layout_find(type_name);
                    if (ti >= 0 && tl_nfields[ti] > 0) {
                        int f0 = field_lookup(node->as.var_decl.name, tl_fields[ti][0]);
                        func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                        if (tl_nfields[ti] > 1) {
                            int f1 = field_lookup(node->as.var_decl.name, tl_fields[ti][1]);
                            if (f1 >= 0)
                                func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
                        }
                        for (int fi = 2; fi < tl_nfields[ti]; fi++) {
                            int fr = field_lookup(node->as.var_decl.name, tl_fields[ti][fi]);
                            if (fr >= 0)
                                func_emit(f, IR_COMMENT, fr, -1, -1, fi, "__load_sret");
                        }
                    }
                } else if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_IDENT &&
                           node->as.var_decl.init->type &&
                           node->as.var_decl.init->type->kind == TYPE_STRUCT) {
                    int ti = type_layout_find(type_name);
                    const char *src = node->as.var_decl.init->as.name;
                    ensure_struct_fields(f, src, type_name);
                    for (int k = 0; k < tl_nfields[ti]; k++)
                        func_emit(f, IR_COPY, field_lookup(node->as.var_decl.name, tl_fields[ti][k]),
                                  field_lookup(src, tl_fields[ti][k]), -1, 0, NULL);
                } else if (node->as.var_decl.init &&
                           (node->as.var_decl.init->kind == AST_DEREF ||
                            (node->as.var_decl.init->kind == AST_UNARY &&
                             node->as.var_decl.init->as.binary.op == TOK_STAR))) {
                    int ti = type_layout_find(type_name);
                    AstNode *in = node->as.var_decl.init;
                    AstNode *p = in->kind == AST_DEREF ? in->as.access.object : in->as.binary.right;
                    int vals[MAX_TYPE_FIELDS];
                    load_struct_fields(f, lower_expr(c, m, f, p), tl_nfields[ti], vals);
                    for (int k = 0; k < tl_nfields[ti]; k++)
                        func_emit(f, IR_COPY, field_lookup(node->as.var_decl.name, tl_fields[ti][k]),
                                  vals[k], -1, 0, NULL);
                } else if (node->as.var_decl.init) {
                    int ti = type_layout_find(type_name);
                    const char *first = (ti >= 0 && tl_nfields[ti] > 0) ? tl_fields[ti][0] : "x";
                    int fr = field_lookup(node->as.var_decl.name, first);
                    if (fr >= 0) {
                        int v = lower_expr(c, m, f, node->as.var_decl.init);
                        func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                    }
                }
            } else {
                int lr = local_get(f, node->as.var_decl.name);
                if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_CALL &&
                    type_name && type_layout_find(type_name) >= 0) {
                    AstNode *call = node->as.var_decl.init;
                    const char *cn = (call->as.call.callee && call->as.call.callee->kind == AST_IDENT)
                        ? call->as.call.callee->as.name : NULL;
                    int n = call->as.call.arg_count;
                    int cargs[64];
                    int cnargs = 0;
                    for (int ai = 0; ai < n && cnargs < 64; ai++) {
                        AstNode *arg = call->as.call.args[ai];
                        Type *at = arg ? arg->type : NULL;
                        if (arg && arg->kind == AST_IDENT && arg->as.name &&
                            at && at->kind == TYPE_STRUCT && at->name) {
                            int ti = type_layout_find(at->name);
                            if (ti >= 0) {
                                ensure_struct_fields(f, arg->as.name, at->name);
                                for (int j = 0; j < tl_nfields[ti] && cnargs < 64; j++) {
                                    int fr = field_lookup(arg->as.name, tl_fields[ti][j]);
                                    if (fr < 0) fr = new_vreg(f);
                                    cargs[cnargs++] = fr;
                                }
                                continue;
                            }
                        }
                        if (arg && arg->kind == AST_STRUCT_LIT) {
                            int nf = arg->as.block.stmt_count;
                            if (at && at->kind == TYPE_STRUCT && at->name) {
                                int ti = type_layout_find(at->name);
                                if (ti >= 0) nf = tl_nfields[ti];
                            }
                            for (int j = 0; j < nf && cnargs < 64; j++) {
                                int fr = new_vreg(f);
                                if (j < arg->as.block.stmt_count && arg->as.block.stmts[j]) {
                                    int v = lower_expr(c, m, f, arg->as.block.stmts[j]);
                                    func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                                } else {
                                    func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                                }
                                cargs[cnargs++] = fr;
                            }
                            continue;
                        }
                        //array arg: pass each element vreg (pass-by-value)
                        if (arg && arg->kind == AST_IDENT) {
                            int abase = 0, alen = 0;
                            if (array_find(arg->as.name, &abase, &alen)) {
                                for (int j = 0; j < alen && cnargs < 64; j++)
                                    cargs[cnargs++] = abase - j;
                                continue;
                            }
                        }
                        cargs[cnargs++] = lower_expr(c, m, f, arg);
                    }
                    for (int ai = 0; ai < cnargs; ai++)
                        func_emit(f, IR_ARG, -1, cargs[ai], -1, ai, NULL);
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, cnargs, cn ? cn : "unknown");
                    ensure_struct_fields(f, node->as.var_decl.name, type_name);
                    int ti2 = type_layout_find(type_name);
                    if (ti2 >= 0 && tl_nfields[ti2] > 0) {
                        int f0 = field_lookup(node->as.var_decl.name, tl_fields[ti2][0]);
                        func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                        if (tl_nfields[ti2] > 1 && rf_lookup(cn) > 1) {
                            int f1 = field_lookup(node->as.var_decl.name, tl_fields[ti2][1]);
                            if (f1 >= 0)
                                func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
                        }
                        for (int fi = 2; fi < tl_nfields[ti2]; fi++) {
                            int fr = field_lookup(node->as.var_decl.name, tl_fields[ti2][fi]);
                            if (fr >= 0)
                                func_emit(f, IR_COMMENT, fr, -1, -1, fi, "__load_sret");
                        }
                    }
                } else if (node->as.var_decl.init) {
                    int v = lower_expr(c, m, f, node->as.var_decl.init);
                    Type *dt = node->as.var_decl.decl_type;
                    Type *it = node->as.var_decl.init->type;
                    if (dt && it) {
                        int df = (dt->kind == TYPE_FLOAT || dt->kind == TYPE_DOUBLE);
                        int ivf = (it->kind == TYPE_FLOAT || it->kind == TYPE_DOUBLE);
                        if (df && !ivf) {
                            int t = new_vreg(f);
                            {
                            int u = (it && it->kind == TYPE_INT && it->is_unsigned) ? 1 : 0;
                            func_emit(f, IR_I2F, t, v, -1, u, NULL);
                        }
                            v = t;
                        } else if (!df && ivf) {
                            int t = new_vreg(f);
                            func_emit(f, IR_F2I, t, v, -1, 0, NULL);
                            v = t;
                        }
                    }
                    func_emit(f, IR_COPY, lr, v, -1, 0, NULL);
                    {
                        const char *pt = ptr_target_lookup(v);
                        if (pt) ptr_target_bind(lr, pt);
                    }
                } else {
                    func_emit(f, IR_IMM, lr, -1, -1, 0, NULL);
                }
            }
        }
