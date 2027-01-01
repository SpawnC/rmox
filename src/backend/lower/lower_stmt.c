//lower_stmt.c

//role: AST statements to IR instructions.
//control flow, defer, generators, returns, and local allocation.
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <ctype.h>

const Type *cur_ret_type;
static int loop_brk_defer[MAX_IR_LOOPS], loop_cont_defer[MAX_IR_LOOPS];
const AstNode *user_prog;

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
        case AST_CONST_DECL:
            lower_var_decl(c, m, f, node);
            break;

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
                    Type *st = cur_ret_type && cur_ret_type->kind == TYPE_STRUCT ? cur_ret_type : re->type;
                    if (re->as.block.stmt_count > 0) {
                        v = lower_expr(c, m, f, re->as.block.stmts[0]);
                        Type *ft = (st && st->fields && st->field_count > 0) ? st->fields[0].type : NULL;
                        if (ft) v = coerce_value(f, v, ft, re->as.block.stmts[0]->type);
                    }
                    if (re->as.block.stmt_count > 1) {
                        v2 = lower_expr(c, m, f, re->as.block.stmts[1]);
                        Type *ft = (st && st->fields && st->field_count > 1) ? st->fields[1].type : NULL;
                        if (ft) v2 = coerce_value(f, v2, ft, re->as.block.stmts[1]->type);
                    }
                    for (int fi = 2; fi < re->as.block.stmt_count; fi++) {
                        int fr = lower_expr(c, m, f, re->as.block.stmts[fi]);
                        Type *ft = (st && st->fields && fi < st->field_count) ? st->fields[fi].type : NULL;
                        if (ft) fr = coerce_value(f, fr, ft, re->as.block.stmts[fi]->type);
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

        case AST_FUNC_DECL:
            lower_func_decl(c, m, node);
            break;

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
