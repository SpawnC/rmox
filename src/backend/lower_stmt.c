//lower_stmt.c

//role: AST statements to IR instructions.
//control flow, defer, generators, returns, and local allocation.
#include "../compiler.h"
#include "../ir.h"
#include "priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <ctype.h>

static const Type *cur_ret_type;
static int loop_brk_defer[MAX_IR_LOOPS], loop_cont_defer[MAX_IR_LOOPS];
static const AstNode *user_prog;

int is_user_func(const char *name) {
    if (!name || !user_prog || user_prog->kind != AST_BLOCK) return 0;
    for (int i = 0; i < user_prog->as.block.stmt_count; i++) {
        const AstNode *d = user_prog->as.block.stmts[i];
        if (d && d->kind == AST_FUNC_DECL && d->as.func.name &&
            strcmp(d->as.func.name, name) == 0)
            return 1;
    }
    return 0;
}

static void loop_push(int cont, int brk) {
    if (loop_sp >= MAX_IR_LOOPS) {
        fprintf(stderr, "rmoxc: error: loops nested too deeply (max %d)\n", MAX_IR_LOOPS);
        exit(1);
    }
    loop_cont[loop_sp] = cont;
    loop_brk[loop_sp] = brk;
    loop_cont_defer[loop_sp] = loop_brk_defer[loop_sp] = defer_n;
    loop_sp++;
}

void lower_stmt(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    if (!node) return;

    switch (node->kind) {
        case AST_BLOCK: {
            int defer_mark = defer_n;
            for (int i = 0; i < node->as.block.stmt_count; i++)
                lower_stmt(c, m, f, node->as.block.stmts[i]);

            lower_defers_from(c, m, f, defer_mark);
            defer_n = defer_mark;
            break;
        }

        case AST_EXPR_STMT:
            lower_expr(c, m, f, node->as.binary.left);
            break;

        case AST_VAR_DECL:
        case AST_CONST_DECL: {
            //top-level const int is compile-time only (no function frame)
            if (!f) {
                if (node->kind == AST_CONST_DECL &&
                    node->as.var_decl.init &&
                    node->as.var_decl.init->kind == AST_INT_LIT)
                    break;
                break;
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
                    break;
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
                break;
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
                            func_emit(f, IR_I2F, t, v, -1, 0, NULL);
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
            break;
        }

        case AST_ASSIGN:
            lower_expr(c, m, f, node);
            break;

        case AST_IF: {
            int else_l = new_label();
            int end_l = new_label();
            int cond = lower_expr(c, m, f, node->as.if_stmt.cond);
            func_emit(f, IR_JZ, -1, cond, -1, else_l, NULL);
            lower_stmt(c, m, f, node->as.if_stmt.then_body);
            func_emit(f, IR_JMP, -1, -1, -1, end_l, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, else_l, NULL);
            lower_stmt(c, m, f, node->as.if_stmt.else_body);
            func_emit(f, IR_LABEL, -1, -1, -1, end_l, NULL);
            break;
        }

        case AST_WHILE: {
            int start = new_label();
            int end = new_label();
            loop_push(start, end);
            func_emit(f, IR_LABEL, -1, -1, -1, start, NULL);
            int cond = lower_expr(c, m, f, node->as.while_stmt.cond);
            func_emit(f, IR_JZ, -1, cond, -1, end, NULL);
            lower_stmt(c, m, f, node->as.while_stmt.body);
            func_emit(f, IR_JMP, -1, -1, -1, start, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
            if (loop_sp > 0) loop_sp--;
            break;
        }

        case AST_FOR: {
            if (node->as.for_stmt.init)
                lower_stmt(c, m, f, node->as.for_stmt.init);
            int start = new_label();
            int cont = new_label();
            int end = new_label();
            loop_push(cont, end);
            func_emit(f, IR_LABEL, -1, -1, -1, start, NULL);
            if (node->as.for_stmt.cond) {
                int cond = lower_expr(c, m, f, node->as.for_stmt.cond);
                func_emit(f, IR_JZ, -1, cond, -1, end, NULL);
            }
            lower_stmt(c, m, f, node->as.for_stmt.body);
            func_emit(f, IR_LABEL, -1, -1, -1, cont, NULL);
            if (node->as.for_stmt.step)
                lower_expr(c, m, f, node->as.for_stmt.step);
            func_emit(f, IR_JMP, -1, -1, -1, start, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
            if (loop_sp > 0) loop_sp--;
            break;
        }

        case AST_FOR_IN: {
            int vr = node->as.for_in.var_name
                ? local_get(f, node->as.for_in.var_name)
                : new_vreg(f);

            int abase = -1, alen = -1;
            int is_array = 0;
            if (node->as.for_in.iterable &&
                node->as.for_in.iterable->kind == AST_IDENT &&
                node->as.for_in.iterable->as.name &&
                array_find(node->as.for_in.iterable->as.name, &abase, &alen)) {
                is_array = 1;
            }

            int idx = new_vreg(f);
            func_emit(f, IR_IMM, idx, -1, -1, 0, NULL);

            int limr = new_vreg(f);
            if (is_array) {
                func_emit(f, IR_IMM, limr, -1, -1, alen, NULL);
            } else if (node->as.for_in.iterable) {
                int limv = lower_expr(c, m, f, node->as.for_in.iterable);
                func_emit(f, IR_COPY, limr, limv, -1, 0, NULL);
            } else {
                func_emit(f, IR_IMM, limr, -1, -1, 0, NULL);
            }

            int start = new_label();
            int cont = new_label();
            int end = new_label();
            loop_push(cont, end);
            func_emit(f, IR_LABEL, -1, -1, -1, start, NULL);
            int cmp = new_vreg(f);
            func_emit(f, IR_CMPLT, cmp, idx, limr, 0, NULL);
            func_emit(f, IR_JZ, -1, cmp, -1, end, NULL);

            if (is_array) {
                int elem = new_vreg(f);
                                //iR_LOAD with b=alen, imm=abase, a=idx -> bounds-checked slot load
                func_emit(f, IR_LOAD, elem, idx, alen, abase, NULL);
                func_emit(f, IR_COPY, vr, elem, -1, 0, NULL);
            } else {
                func_emit(f, IR_COPY, vr, idx, -1, 0, NULL);
            }

            lower_stmt(c, m, f, node->as.for_in.body);
            func_emit(f, IR_LABEL, -1, -1, -1, cont, NULL);
            int one = new_vreg(f);
            func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
            int nxt = new_vreg(f);
            func_emit(f, IR_ADD, nxt, idx, one, 0, NULL);
            func_emit(f, IR_COPY, idx, nxt, -1, 0, NULL);
            func_emit(f, IR_JMP, -1, -1, -1, start, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
            if (loop_sp > 0) loop_sp--;
            break;
        }

        case AST_SWITCH: {
            int v = lower_expr(c, m, f, node->as.switch_stmt.cond);
            int end = new_label();
            int ncase = node->as.switch_stmt.case_count;
            int *body_labs = ncase > 0 ? xmalloc(sizeof(int) * (size_t)ncase) : NULL;
            for (int i = 0; i < ncase; i++)
                body_labs[i] = new_label();
            int def_lab = node->as.switch_stmt.default_body ? new_label() : end;

            int outer_cont = loop_sp > 0 ? loop_cont[loop_sp - 1] : end;
            int outer_mark = loop_sp > 0 ? loop_cont_defer[loop_sp - 1] : defer_n;
            loop_push(outer_cont, end);
            loop_cont_defer[loop_sp - 1] = outer_mark;
            for (int i = 0; i < ncase; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                if (!cs || !cs->as.case_stmt.value) continue;
                int cv = lower_expr(c, m, f, cs->as.case_stmt.value);
                int cmp = new_vreg(f);
                func_emit(f, IR_CMPEQ, cmp, v, cv, 0, NULL);
                func_emit(f, IR_JNZ, -1, cmp, -1, body_labs[i], NULL);
            }
            func_emit(f, IR_JMP, -1, -1, -1, def_lab, NULL);
            for (int i = 0; i < ncase; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                func_emit(f, IR_LABEL, -1, -1, -1, body_labs[i], NULL);
                if (cs && cs->as.case_stmt.body)
                    lower_stmt(c, m, f, cs->as.case_stmt.body);
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
            }
            if (node->as.switch_stmt.default_body) {
                func_emit(f, IR_LABEL, -1, -1, -1, def_lab, NULL);
                lower_stmt(c, m, f, node->as.switch_stmt.default_body);
            }
            func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
            if (loop_sp > 0) loop_sp--;
            free(body_labs);
            break;
        }

        case AST_BREAK:
            if (loop_sp > 0) {
                                //defers for current block depth - run all active defers
                lower_defers_from(c, m, f, loop_brk_defer[loop_sp - 1]);
                func_emit(f, IR_JMP, -1, -1, -1, loop_brk[loop_sp - 1], NULL);
            }
            break;
        case AST_CONTINUE:
            if (loop_sp > 0) {
                lower_defers_from(c, m, f, loop_cont_defer[loop_sp - 1]);
                func_emit(f, IR_JMP, -1, -1, -1, loop_cont[loop_sp - 1], NULL);
            }
            break;

        case AST_RETURN: {
            int v = -1, v2 = -1;
            if (node->as.ret_expr) {
                AstNode *re = node->as.ret_expr;
                if (f && f->ret_nfields > 0 && re->kind == AST_IDENT && f->ret_type_name) {
                    ensure_struct_fields(f, re->as.name, f->ret_type_name);
                    int ti = type_layout_find(f->ret_type_name);
                    if (ti >= 0 && tl_nfields[ti] > 0) {
                        v = field_lookup(re->as.name, tl_fields[ti][0]);
                        if (tl_nfields[ti] > 1)
                            v2 = field_lookup(re->as.name, tl_fields[ti][1]);
                        for (int fi = 2; fi < tl_nfields[ti]; fi++) {
                            int fr = field_lookup(re->as.name, tl_fields[ti][fi]);
                            if (fr >= 0)
                                func_emit(f, IR_COMMENT, -1, fr, -1, fi, "__store_sret");
                        }
                    }
                } else if (f && f->ret_nfields > 0 && re->kind == AST_STRUCT_LIT) {
                    if (re->as.block.stmt_count > 0)
                        v = lower_expr(c, m, f, re->as.block.stmts[0]);
                    if (re->as.block.stmt_count > 1)
                        v2 = lower_expr(c, m, f, re->as.block.stmts[1]);
                    for (int fi = 2; fi < re->as.block.stmt_count; fi++) {
                        int fr = lower_expr(c, m, f, re->as.block.stmts[fi]);
                        func_emit(f, IR_COMMENT, -1, fr, -1, fi, "__store_sret");
                    }
                } else if (f && f->ret_nfields > 0 && re->type && re->type->kind == TYPE_STRUCT &&
                           (re->kind == AST_DEREF ||
                            (re->kind == AST_UNARY && re->as.binary.op == TOK_STAR))) {
                    int vals[MAX_TYPE_FIELDS];
                    AstNode *p = re->kind == AST_DEREF ? re->as.access.object : re->as.binary.right;
                    load_struct_fields(f, lower_expr(c, m, f, p), f->ret_nfields, vals);
                    v = vals[0];
                    if (f->ret_nfields > 1) v2 = vals[1];
                    for (int fi = 2; fi < f->ret_nfields; fi++)
                        func_emit(f, IR_COMMENT, -1, vals[fi], -1, fi, "__store_sret");
                } else if (f && f->ret_nfields > 1 && re->kind == AST_CALL) {
                    //return other(): forward the second field too (3+ are already in sret)
                    v = lower_expr(c, m, f, re);
                    v2 = new_vreg(f);
                    func_emit(f, IR_COMMENT, v2, -1, -1, 1, "__capture_rdx");
                } else {
                    v = lower_expr(c, m, f, re);
                    v = coerce_value(f, v, cur_ret_type, re->type);
                }
            }
            if (defer_n > 0) {
                //defers must not change an already computed return value
                if (v >= 0) {
                    int t = new_vreg(f);
                    func_emit(f, IR_COPY, t, v, -1, 0, NULL);
                    v = t;
                }
                if (v2 >= 0) {
                    int t = new_vreg(f);
                    func_emit(f, IR_COPY, t, v2, -1, 0, NULL);
                    v2 = t;
                }
            }
            lower_defers_from(c, m, f, 0);
            if (f && f->ret_nfields > 1)
                func_emit(f, IR_RET, -1, v, v2, f->ret_nfields, NULL);
            else if (v >= 0)
                func_emit(f, IR_RET, -1, v, -1, 0, NULL);
            else
                func_emit(f, IR_RET, -1, -1, -1, 0, NULL);
            break;
        }

        case AST_YIELD: {
            int resume = new_label();
            int v;
            if (node->as.ret_expr)
                v = lower_expr(c, m, f, node->as.ret_expr);
            else {
                v = new_vreg(f);
                func_emit(f, IR_IMM, v, -1, -1, 0, NULL);
            }
            //any yield makes the function a generator (gen keyword optional)
            if (f) {
                f->is_gen = 1;
                f->yield_labels = xrealloc(f->yield_labels, sizeof(int) * (f->yield_count + 1));
                f->yield_labels[f->yield_count++] = resume;
            }
            func_emit(f, IR_YIELD, -1, v, -1, resume, NULL);
            func_emit(f, IR_LABEL, -1, -1, -1, resume, NULL);
            break;
        }

        case AST_DEFER:

            func_emit(f, IR_COMMENT, -1, -1, -1, 0, "defer registered");
            if (node->as.defer_stmt && defer_n < MAX_IR_DEFER)
                defer_nodes[defer_n++] = node->as.defer_stmt;
            break;

        case AST_SPAWN:

            lower_expr(c, m, f, node);
            break;

        case AST_AWAIT:
            lower_expr(c, m, f, node);
            break;

        case AST_UNSAFE_BLOCK:
            if (node->as.defer_stmt)
                lower_stmt(c, m, f, node->as.defer_stmt);
            break;

        case AST_ASM:
            if (node->as.asm_stmt.code) {
                                //prefix "!" marks raw asm text
                size_t n = strlen(node->as.asm_stmt.code);
                char *raw = xmalloc(n + 2);
                raw[0] = '!';
                memcpy(raw + 1, node->as.asm_stmt.code, n + 1);
                func_emit(f, IR_COMMENT, -1, -1, -1, 0, raw);
            }
            break;

        case AST_FUNC_DECL: {
            //header-only prototype from .rmh: typecheck only, no ir
            if (!node->as.func.body) break;
            IrFunc *nf = mod_add_func(m, node->as.func.name ? node->as.func.name : "fn");
            nf->is_gc = node->as.func.is_gc;
            nf->is_gen = node->as.func.is_gen;
            nf->is_async = node->as.func.is_async;
            nf->ret_nfields = 0;
            nf->ret_type_name = NULL;
            if (node->as.func.return_type && node->as.func.return_type->kind == TYPE_STRUCT) {
                const char *tn = node->as.func.return_type->name;
                int ti = tn ? type_layout_find(tn) : -1;
                int nflds = 0;
                if (ti >= 0) nflds = tl_nfields[ti];
                else if (node->as.func.return_type->field_count > 0)
                    nflds = node->as.func.return_type->field_count;
                if (nflds <= 0 && tn) nflds = 2;
                if (nflds > MAX_TYPE_FIELDS) nflds = MAX_TYPE_FIELDS;
                nf->ret_nfields = nflds;
                nf->ret_type_name = tn ? strndup_own(tn, strlen(tn)) : NULL;
                rf_register(node->as.func.name, nflds);
            }
            locals_clear();
            fields_clear();
            arrays_clear();
            loop_sp = 0;
            defer_n = 0;

            cur_ret_type = node->as.func.return_type;

            int abi_n = 0;
            int np = node->as.func.param_count;
            int *slot0 = xmalloc(sizeof(int) * (size_t)(np > 0 ? np : 1));
            int *width = xmalloc(sizeof(int) * (size_t)(np > 0 ? np : 1));
            for (int i = 0; i < np; i++) {
                const char *pname = node->as.func.param_names[i];
                Type *pt = node->as.func.param_types ? node->as.func.param_types[i] : NULL;
                width[i] = 0;
                if (pt && pt->kind == TYPE_ARRAY && pt->array_size > 0)
                    width[i] = pt->array_size > 4096 ? 4096 : pt->array_size;
                else if (pt && pt->kind == TYPE_STRUCT && pt->name) {
                    int ti = type_layout_find(pt->name);
                    if (ti >= 0) width[i] = tl_nfields[ti];
                }
                if (width[i] > 0) {
                    slot0[i] = new_vreg(nf);
                    for (int j = 1; j < width[i]; j++)
                        (void)new_vreg(nf);
                    abi_n += width[i];
                } else {
                    slot0[i] = local_get(nf, pname);
                    abi_n++;
                }
            }
            for (int i = 0; i < np; i++) {
                const char *pname = node->as.func.param_names[i];
                Type *pt = node->as.func.param_types[i];
                if (width[i] <= 0) continue;
                if (pt->kind == TYPE_ARRAY) {
                    int base = 0, alen = 0;
                    array_bind(nf, pname, width[i]);
                    if (array_find(pname, &base, &alen))
                        for (int j = 0; j < alen; j++)
                            func_emit(nf, IR_COPY, base - j, slot0[i] + j, -1, 0, NULL);
                } else {
                    int ti = type_layout_find(pt->name);
                    ensure_struct_fields(nf, pname, pt->name);
                    for (int j = 0; j < width[i]; j++)
                        func_emit(nf, IR_COPY, field_lookup(pname, tl_fields[ti][j]),
                                  slot0[i] + j, -1, 0, NULL);
                }
            }
            free(slot0);
            free(width);
            nf->n_params = abi_n;
            lower_stmt(c, m, nf, node->as.func.body);

            lower_defers_from(c, m, nf, 0);
            defer_n = 0;
            {
                int need_ret = 1;
                if (nf->inst_count > 0) {
                    IrOp last = nf->insts[nf->inst_count - 1].op;
                    if (last == IR_RET || last == IR_YIELD)
                        need_ret = 0;
                }
                if (need_ret)
                    func_emit(nf, IR_RET, -1, -1, -1, 0, NULL);
            }
            locals_clear();
            fields_clear();
            arrays_clear();
            break;
        }

        case AST_STRUCT_DECL: {
            if (node->as.struct_decl.name && node->as.struct_decl.field_count > 0) {
                char *names[MAX_TYPE_FIELDS];
                int n = node->as.struct_decl.field_count < MAX_TYPE_FIELDS
                        ? node->as.struct_decl.field_count : MAX_TYPE_FIELDS;
                for (int i = 0; i < n; i++) {
                    names[i] = (char*)node->as.struct_decl.fields[i].name;
                    if (!names[i]) names[i] = (char*)"f";
                }
                type_layout_add(node->as.struct_decl.name, names, n);
            }
            break;
        }
        case AST_ENUM_DECL:
            if (node->as.enum_decl.variants) {
                for (int i = 0; i < node->as.enum_decl.variant_count; i++) {
                    EnumVariant *v = &node->as.enum_decl.variants[i];
                    if (v && v->name)
                        enum_const_add(v->name, v->value);
                }
            }
            break;
        case AST_THROW: {
            //runtime panic path (message optional)
            if (node->as.ret_expr) {
                int v = lower_expr(c, m, f, node->as.ret_expr);
                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 1, "panic");
            } else {
                int msg = new_vreg(f);
                int sid = mod_string(m, "throw");
                func_emit(f, IR_LEA_STR, msg, -1, -1, sid, NULL);
                func_emit(f, IR_ARG, -1, msg, -1, 0, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 1, "panic");
            }
            break;
        }
        case AST_IMPORT:
        case AST_EXPORT:
        case AST_TYPEDEF:
        case AST_MACRO_OVERRIDE:
            break;

        default:
            if (c && node) {
                c->error_count++;
                c->had_error = true;
                fprintf(stderr, "rmoxc: internal: unhandled statement kind %d in IR lower\n",
                        (int)node->kind);
            }
            break;
    }
}


bool ir_lower(Compiler *c, AstNode *program, IrModule *out) {
    mod_init(out);
    next_label_id = 1;
    rf_n = 0;
    locals_clear();
    fields_clear();
    arrays_clear();
    loop_sp = 0;
    defer_n = 0;
    enum_const_count = 0;
    if (!program) return false;
    user_prog = program;

    //two passes: layouts/enums first, then functions. order-independent
    //struct usage inside funcs no longer depends on source order.
    if (program->kind == AST_BLOCK) {
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_STRUCT_DECL || d->kind == AST_ENUM_DECL ||
                d->kind == AST_CONST_DECL || d->kind == AST_TYPEDEF)
                lower_stmt(c, out, NULL, d);
        }
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_FUNC_DECL)
                lower_stmt(c, out, NULL, d);
        }
    } else {
        lower_stmt(c, out, NULL, program);
    }

    if (c && (c->error_count > 0 || c->had_error))
        return false;
    return true;
}


bool ir_lower_program(Compiler *c, AstNode *program, IrModule *out);



bool ir_compile(Compiler *c, AstNode *program, const char *out_path) {
    IrModule mod;
    mod_init(&mod);
    next_label_id = 1;
    locals_clear();
    fields_clear();
    loop_sp = 0;

    if (!program) return false;

    enum_const_count = 0;

    if (program->kind == AST_BLOCK) {
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_STRUCT_DECL || d->kind == AST_ENUM_DECL)
                lower_stmt(c, &mod, NULL, d);
        }
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_FUNC_DECL)
                lower_stmt(c, &mod, NULL, d);
        }
    } else {
        lower_stmt(c, &mod, NULL, program);
    }

    ir_optimize_module(&mod);
    //codegen via ncg_compile_to_obj.
    (void)out_path;
    (void)c;
    ir_module_free(&mod);
    return true;
}
