//lower_call.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

int lower_expr_call(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    if (!node) return new_vreg(f);
    switch (node->kind) {
        case AST_CALL: {
            const char *fname = "unknown";
            if (node->as.call.callee && node->as.call.callee->kind == AST_IDENT)
                fname = node->as.call.callee->as.name;
            const char *bname = is_user_func(fname) ? "" : fname;
            Type *fty = node->as.call.callee ? node->as.call.callee->type : NULL;
            if (fty && fty->kind == TYPE_PTR) fty = fty->base;
            if (fty && fty->kind != TYPE_FUNC) fty = NULL;

            if (fname && strcmp(bname, "strlen") == 0 && node->as.call.arg_count == 1 &&
                node->as.call.args[0] && node->as.call.args[0]->kind == AST_STRING_LIT) {
                const char *s = node->as.call.args[0]->as.str_val ? node->as.call.args[0]->as.str_val : "";
                long long len = 0;
                for (const char *p = s; *p; ) {
                    if (p[0] == '\\' && p[1]) { len++; p += 2; }
                    else { len++; p++; }
                }
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, len, NULL);
                return dst;
            }

            if (fname && strcmp(bname, "strcmp") == 0 && node->as.call.arg_count == 2 &&
                node->as.call.args[0] && node->as.call.args[0]->kind == AST_STRING_LIT &&
                node->as.call.args[1] && node->as.call.args[1]->kind == AST_STRING_LIT) {
                const char *a = node->as.call.args[0]->as.str_val ? node->as.call.args[0]->as.str_val : "";
                const char *b = node->as.call.args[1]->as.str_val ? node->as.call.args[1]->as.str_val : "";
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, (int64_t)strcmp(a, b), NULL);
                return dst;
            }

            if (fname && strcmp(bname, "strbuf") == 0) {
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 0, "__rmox_strbuf_ptr");
                return dst;
            }

            if (fname && strcmp(bname, "len") == 0 && node->as.call.arg_count == 1) {
                AstNode *arg = node->as.call.args[0];
                int64_t n = -1;
                if (arg && arg->kind == AST_IDENT && arg->as.name) {
                    int base = 0, alen = 0;
                    if (array_find(arg->as.name, &base, &alen))
                        n = alen;
                }
                if (n < 0 && arg && arg->type && arg->type->kind == TYPE_ARRAY &&
                    arg->type->array_size > 0)
                    n = arg->type->array_size;
                if (n >= 0) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, n, NULL);
                    return dst;
                }
                //strings and other runtime lengths go through strlen.
                if (arg) {
                    int v = lower_expr(c, m, f, arg);
                    func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, 1, "strlen");
                    return dst;
                }
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                return dst;
            }

            if ((strcmp(bname, "print_float") == 0 || strcmp(bname, "print_int") == 0) &&
                node->as.call.arg_count == 1) {
                Type want = {0};
                want.kind = bname[6] == 'f' ? TYPE_FLOAT : TYPE_INT;
                int v = lower_expr(c, m, f, node->as.call.args[0]);
                Type *at = node->as.call.args[0]->type;
                const char *calln = fname;
                if (strcmp(bname, "print_int") == 0 && at && at->kind == TYPE_INT && at->is_unsigned) {
                    calln = "print_uint";
                    want.is_unsigned = 1;
                    want.width = at->width > 0 ? at->width : 64;
                }
                v = coerce_value(f, v, &want, at);
                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 1, calln);
                return dst;
            }

            //clamp(x, lo, hi) -> min(max(x, lo), hi)
            if (fname && strcmp(bname, "clamp") == 0 && node->as.call.arg_count == 3) {
                int x = lower_expr(c, m, f, node->as.call.args[0]);
                int lo = lower_expr(c, m, f, node->as.call.args[1]);
                int hi = lower_expr(c, m, f, node->as.call.args[2]);
                func_emit(f, IR_ARG, -1, x, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, lo, -1, 1, NULL);
                int mxv = new_vreg(f);
                func_emit(f, IR_CALL, mxv, -1, -1, 2, "max");
                func_emit(f, IR_ARG, -1, mxv, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, hi, -1, 1, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 2, "min");
                return dst;
            }
            if (fname && strcmp(bname, "sign") == 0 && node->as.call.arg_count == 1) {
                int v = lower_expr(c, m, f, node->as.call.args[0]);
                //sign(x): (x>0)-(x<0)
                int gt = new_vreg(f);
                int lt = new_vreg(f);
                int z = new_vreg(f);
                func_emit(f, IR_IMM, z, -1, -1, 0, NULL);
                func_emit(f, IR_CMPGT, gt, v, z, 0, NULL);
                func_emit(f, IR_CMPLT, lt, v, z, 0, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_SUB, dst, gt, lt, 0, NULL);
                return dst;
            }
            if (fname && strcmp(bname, "assert") == 0 && node->as.call.arg_count >= 1) {
                int v = lower_expr(c, m, f, node->as.call.args[0]);
                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 1, "assert");
                return dst;
            }

            //in gc functions heap ops go through the collector.
            //gC builtins: language uses 1-arg gc_alloc(size); C API needs
            //(size, type_id, flags). raw_alloc inside gc funcs is the same.
            if (fname && (strcmp(bname, "gc_alloc") == 0 ||
                          (f && f->is_gc && strcmp(bname, "raw_alloc") == 0))) {
                int av = 0;
                if (node->as.call.arg_count >= 1)
                    av = lower_expr(c, m, f, node->as.call.args[0]);
                else {
                    av = new_vreg(f);
                    func_emit(f, IR_IMM, av, -1, -1, 0, NULL);
                }
                int tid = new_vreg(f);
                func_emit(f, IR_IMM, tid, -1, -1, 0, NULL); // GC_TYPE_RAW
                int fl = new_vreg(f);
                func_emit(f, IR_IMM, fl, -1, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, av, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, tid, -1, 1, NULL);
                func_emit(f, IR_ARG, -1, fl, -1, 2, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 3, "gc_alloc");
                return dst;
            }
            if (fname && strcmp(bname, "gc_collect") == 0) {
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 0, "gc_collect");
                return dst;
            }
            if (fname && strcmp(bname, "gc_strdup") == 0 && node->as.call.arg_count >= 1) {
                int av = lower_expr(c, m, f, node->as.call.args[0]);
                func_emit(f, IR_ARG, -1, av, -1, 0, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 1, "gc_strdup");
                return dst;
            }
            if (f && f->is_gc && fname && strcmp(bname, "raw_free") == 0) {
                //free is a no-op under GC
                if (node->as.call.arg_count >= 1)
                    (void)lower_expr(c, m, f, node->as.call.args[0]);
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                return dst;
            }
            if (f && f->is_gc && fname && strcmp(bname, "raw_realloc") == 0) {
                //remap to gc_realloc_gc(ptr, size)
                int n = node->as.call.arg_count;
                if (n >= 1) {
                    int a0 = lower_expr(c, m, f, node->as.call.args[0]);
                    func_emit(f, IR_ARG, -1, a0, -1, 0, NULL);
                }
                if (n >= 2) {
                    int a1 = lower_expr(c, m, f, node->as.call.args[1]);
                    func_emit(f, IR_ARG, -1, a1, -1, 1, NULL);
                }
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, n >= 2 ? 2 : 1, "gc_realloc_gc");
                return dst;
            }
            if (fname && strcmp(bname, "abs") == 0 && node->as.call.arg_count == 1) {
                int64_t cv;
                if (const_eval(node->as.call.args[0], &cv)) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, cv < 0 ? -cv : cv, NULL);
                    return dst;
                }
                int v = lower_expr(c, m, f, node->as.call.args[0]);
                int zero = new_vreg(f);
                int cmp = new_vreg(f);
                int neg = new_vreg(f);
                int dst = new_vreg(f);
                int pos = new_label();
                int end = new_label();
                func_emit(f, IR_IMM, zero, -1, -1, 0, NULL);
                func_emit(f, IR_CMPLT, cmp, v, zero, 0, NULL);
                func_emit(f, IR_JZ, -1, cmp, -1, pos, NULL);
                func_emit(f, IR_NEG, neg, v, -1, 0, NULL);
                func_emit(f, IR_COPY, dst, neg, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, pos, NULL);
                func_emit(f, IR_COPY, dst, v, -1, 0, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }

            if (fname && (strcmp(bname, "min") == 0 || strcmp(bname, "max") == 0) &&
                node->as.call.arg_count == 2) {
                int64_t a, b;
                if (const_eval(node->as.call.args[0], &a) &&
                    const_eval(node->as.call.args[1], &b)) {
                    int dst = new_vreg(f);
                    long long r = (bname[1] == 'i')
                        ? (a < b ? a : b) : (a > b ? a : b);
                    func_emit(f, IR_IMM, dst, -1, -1, r, NULL);
                    return dst;
                }
                int L = lower_expr(c, m, f, node->as.call.args[0]);
                int R = lower_expr(c, m, f, node->as.call.args[1]);
                int cmp = new_vreg(f);
                int dst = new_vreg(f);
                int take_l = new_label();
                int end = new_label();
                if (bname[1] == 'i')
                    func_emit(f, IR_CMPLT, cmp, L, R, 0, NULL);
                else
                    func_emit(f, IR_CMPGT, cmp, L, R, 0, NULL);
                func_emit(f, IR_JNZ, -1, cmp, -1, take_l, NULL);
                func_emit(f, IR_COPY, dst, R, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, take_l, NULL);
                func_emit(f, IR_COPY, dst, L, -1, 0, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }


            //print("%int", x) / print("a=%int b=%str\n", a, s) / print("%%")
            //expands to print_int / print / print_str / print_char / print_float
            if (fname && (strcmp(bname, "print") == 0 || strcmp(bname, "printf") == 0) &&
                node->as.call.arg_count >= 1 &&
                node->as.call.args[0] &&
                node->as.call.args[0]->kind == AST_STRING_LIT) {
                const char *fmt = node->as.call.args[0]->as.str_val
                    ? node->as.call.args[0]->as.str_val : "";
                int has_spec = 0;
                int has_pctpct = 0;
                for (const char *q = fmt; *q; q++) {
                    if (q[0] == '%' && q[1]) {
                        if (q[1] == '%') { has_pctpct = 1; q++; continue; }
                        if (strncmp(q, "%int", 4) == 0 ||
                            strncmp(q, "%str", 4) == 0 ||
                            strncmp(q, "%char", 5) == 0 ||
                            strncmp(q, "%float", 6) == 0 ||
                            strncmp(q, "%d", 2) == 0 ||
                            strncmp(q, "%c", 2) == 0 ||
                            strncmp(q, "%s", 2) == 0) {
                            has_spec = 1;
                            break;
                        }
                    }
                }
                if (has_spec || has_pctpct) {
                    int argc = node->as.call.arg_count;
                    int argi = 1;
                    char chunk[512];
                    int ci = 0;
                    const char *p = fmt;
                    while (*p) {
                        if (p[0] == '%' && p[1]) {
                            if (ci > 0) {
                                chunk[ci] = 0;
                                int sid = mod_string(m, chunk);
                                int sr = new_vreg(f);
                                func_emit(f, IR_LEA_STR, sr, -1, -1, sid, NULL);
                                func_emit(f, IR_ARG, -1, sr, -1, 0, NULL);
                                int tmp = new_vreg(f);
                                func_emit(f, IR_CALL, tmp, -1, -1, 1, "print");
                                ci = 0;
                            }
                            if (p[1] == '%') {
                                int sid = mod_string(m, "%");
                                int sr = new_vreg(f);
                                func_emit(f, IR_LEA_STR, sr, -1, -1, sid, NULL);
                                func_emit(f, IR_ARG, -1, sr, -1, 0, NULL);
                                int tmp = new_vreg(f);
                                func_emit(f, IR_CALL, tmp, -1, -1, 1, "print");
                                p += 2;
                                continue;
                            }
                            const char *calln = NULL;
                            int adv = 0;
                            if (strncmp(p, "%int", 4) == 0) { calln = "print_int"; adv = 4; }
                            else if (strncmp(p, "%str", 4) == 0) { calln = "print_str"; adv = 4; }
                            else if (strncmp(p, "%char", 5) == 0) { calln = "print_char"; adv = 5; }
                            else if (strncmp(p, "%float", 6) == 0) { calln = "print_float"; adv = 6; }
                            else if (strncmp(p, "%d", 2) == 0) { calln = "print_int"; adv = 2; }
                            else if (strncmp(p, "%c", 2) == 0) { calln = "print_char"; adv = 2; }
                            else if (strncmp(p, "%s", 2) == 0) { calln = "print_str"; adv = 2; }
                            else {
                                if (ci < (int)sizeof(chunk) - 1) chunk[ci++] = *p;
                                p++;
                                continue;
                            }
                            if (argi < argc && node->as.call.args[argi]) {
                                int v = lower_expr(c, m, f, node->as.call.args[argi]);
                                Type want = {0};
                                if (strcmp(calln, "print_float") == 0)
                                    want.kind = TYPE_FLOAT;
                                else if (strcmp(calln, "print_str") == 0)
                                    want.kind = TYPE_STRING;
                                else
                                    want.kind = TYPE_INT;
                                v = coerce_value(f, v, &want, node->as.call.args[argi]->type);
                                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                                int tmp = new_vreg(f);
                                func_emit(f, IR_CALL, tmp, -1, -1, 1, calln);
                                argi++;
                            }
                            p += adv;
                            continue;
                        }
                        if (ci < (int)sizeof(chunk) - 1)
                            chunk[ci++] = *p;
                        p++;
                    }
                    if (ci > 0) {
                        chunk[ci] = 0;
                        int sid = mod_string(m, chunk);
                        int sr = new_vreg(f);
                        func_emit(f, IR_LEA_STR, sr, -1, -1, sid, NULL);
                        func_emit(f, IR_ARG, -1, sr, -1, 0, NULL);
                        int tmp = new_vreg(f);
                        func_emit(f, IR_CALL, tmp, -1, -1, 1, "print");
                    }
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                    return dst;
                }
            }

                        //two-phase call lowering: evaluate ALL args first (so nested
            //calls finish and do not interleave IR_ARG into arg_buf), then
            //emit IR_ARG sequence, then IR_CALL.
            int n = node->as.call.arg_count;
            int arg_vs[64];
            int arg_nslots = 0;
            for (int i = 0; i < n && arg_nslots < 64; i++) {
                AstNode *arg = node->as.call.args[i];
                Type *at = arg ? arg->type : NULL;
                //any IDENT with bound fields -> expand all in field-table order

                if (arg && arg->kind == AST_IDENT && arg->as.name && var_field_count(arg->as.name) > 0) {
                    int vf = var_field_count(arg->as.name);
                    size_t vl = strlen(arg->as.name);
                    for (int fi = 0; fi < fld_count && arg_nslots < 64; fi++) {
                        if (fld_keys[fi] && strncmp(fld_keys[fi], arg->as.name, vl) == 0 &&
                            fld_keys[fi][vl] == '.') {
                            arg_vs[arg_nslots++] = fld_regs[fi];
                        }
                    }
                    if (arg_nslots > 0 && vf > 0) continue;
                }
                if (arg && arg->kind == AST_IDENT && arg->as.name &&
                    ((at && at->kind == TYPE_STRUCT) || var_field_count(arg->as.name) > 0)) {
                    const char *tn = (at && at->kind == TYPE_STRUCT && at->name) ? at->name : NULL;
                    int ti = tn ? type_layout_find(tn) : -1;
                    if (ti < 0 && at && at->kind == TYPE_STRUCT && at->field_count > 0) {
                        char *names[MAX_TYPE_FIELDS];
                        int nf = at->field_count < MAX_TYPE_FIELDS ? at->field_count : MAX_TYPE_FIELDS;
                        for (int j = 0; j < nf; j++)
                            names[j] = (char *)(at->fields[j].name ? at->fields[j].name : "f");
                        if (tn) type_layout_add(tn, names, nf);
                        ti = tn ? type_layout_find(tn) : -1;
                    }
                    if (ti >= 0) {
                        ensure_struct_fields(f, arg->as.name, tn);
                        for (int j = 0; j < tl_nfields[ti] && arg_nslots < 64; j++) {
                            int fr = field_lookup(arg->as.name, tl_fields[ti][j]);
                            if (fr < 0) fr = new_vreg(f);
                            arg_vs[arg_nslots++] = fr;
                        }
                        continue;
                    }
                    //last resort: any bound fields x,y,z

                    {
                        static const char *defs[] = {"x","y","z","w","a","b","c","d"};
                        int any = 0;
                        for (int j = 0; j < 8 && arg_nslots < 64; j++) {
                            int fr = field_lookup(arg->as.name, defs[j]);
                            if (fr >= 0) { arg_vs[arg_nslots++] = fr; any = 1; }
                        }
                        if (any) continue;
                    }
                }
                if (arg && arg->kind == AST_STRUCT_LIT && at && at->kind == TYPE_STRUCT && at->name) {
                    int ti = type_layout_find(at->name);
                    int nfields = ti >= 0 ? tl_nfields[ti] : arg->as.block.stmt_count;
                    for (int j = 0; j < nfields && arg_nslots < 64; j++) {
                        int fr = new_vreg(f);
                        if (j < arg->as.block.stmt_count && arg->as.block.stmts[j]) {
                            int v = lower_expr(c, m, f, arg->as.block.stmts[j]);
                            Type *ft = (at && at->fields && j < at->field_count) ? at->fields[j].type : NULL;
                            if (ft) v = coerce_value(f, v, ft, arg->as.block.stmts[j]->type);
                            func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                        } else {
                            func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                        }
                        arg_vs[arg_nslots++] = fr;
                    }
                    continue;
                }
                //call returning struct -> expand fields into args

                if (arg && arg->kind == AST_CALL && at && at->kind == TYPE_STRUCT && at->name) {
                    int ti = type_layout_find(at->name);
                    const char *cn = (arg->as.call.callee && arg->as.call.callee->kind == AST_IDENT)
                        ? arg->as.call.callee->as.name : NULL;
                    int nca = arg->as.call.arg_count;
                    int ca[32];
                    int nca2 = nca < 32 ? nca : 32;
                    for (int ai = 0; ai < nca2; ai++)
                        ca[ai] = lower_expr(c, m, f, arg->as.call.args[ai]);
                    for (int ai = 0; ai < nca2; ai++)
                        func_emit(f, IR_ARG, -1, ca[ai], -1, ai, NULL);
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, nca2, cn ? cn : "unknown");
                    static int tmpc = 0;
                    char tname[64];
                    snprintf(tname, sizeof tname, "$argret%d", tmpc++);
                    ensure_struct_fields(f, tname, at->name);
                    if (ti >= 0 && tl_nfields[ti] > 0) {
                        int f0 = field_lookup(tname, tl_fields[ti][0]);
                        if (f0 >= 0) func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                        if (tl_nfields[ti] > 1) {
                            int f1 = field_lookup(tname, tl_fields[ti][1]);
                            if (f1 >= 0)
                                func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
                        }
                        for (int fi = 2; fi < tl_nfields[ti]; fi++) {
                            int fr = field_lookup(tname, tl_fields[ti][fi]);
                            if (fr >= 0)
                                func_emit(f, IR_COMMENT, fr, -1, -1, fi, "__load_sret");
                        }
                        for (int j = 0; j < tl_nfields[ti] && arg_nslots < 64; j++) {
                            int fr = field_lookup(tname, tl_fields[ti][j]);
                            if (fr >= 0) arg_vs[arg_nslots++] = fr;
                        }
                    } else {
                        arg_vs[arg_nslots++] = dst;
                    }
                    continue;
                }
                //struct lit without relying on type name - expand elements

                if (arg && arg->kind == AST_STRUCT_LIT) {
                    int nfields = arg->as.block.stmt_count;
                    if (at && at->kind == TYPE_STRUCT && at->name) {
                        int ti = type_layout_find(at->name);
                        if (ti >= 0) nfields = tl_nfields[ti];
                    }
                    for (int j = 0; j < nfields && arg_nslots < 64; j++) {
                        int fr = new_vreg(f);
                        if (j < arg->as.block.stmt_count && arg->as.block.stmts[j]) {
                            int v = lower_expr(c, m, f, arg->as.block.stmts[j]);
                            Type *ft = (at && at->fields && j < at->field_count) ? at->fields[j].type : NULL;
                            if (ft) v = coerce_value(f, v, ft, arg->as.block.stmts[j]->type);
                            func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                        } else {
                            func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                        }
                        arg_vs[arg_nslots++] = fr;
                    }
                    continue;
                }
                //array identifier: expand element vregs (pass-by-value)
                if (arg && arg->kind == AST_IDENT) {
                    int abase = 0, alen = 0;
                    if (array_find(arg->as.name, &abase, &alen)) {
                        for (int j = 0; j < alen && arg_nslots < 64; j++)
                            arg_vs[arg_nslots++] = abase - j;
                        continue;
                    }
                }
                if (arg && at && at->kind == TYPE_STRUCT && at->name &&
                    (arg->kind == AST_DEREF ||
                     (arg->kind == AST_UNARY && arg->as.binary.op == TOK_STAR))) {
                    int ti = type_layout_find(at->name);
                    if (ti >= 0 && arg_nslots + tl_nfields[ti] <= 64) {
                        int ptr = lower_addr(c, m, f, arg);
                        load_struct_fields(f, ptr, tl_nfields[ti], &arg_vs[arg_nslots]);
                        arg_nslots += tl_nfields[ti];
                        continue;
                    }
                }
                int ar = lower_expr(c, m, f, arg);
                if (fty && i < fty->param_count && fty->param_types)
                    ar = coerce_value(f, ar, fty->param_types[i], at);
                arg_vs[arg_nslots++] = ar;
            }
            for (int i = 0; i < arg_nslots; i++)
                func_emit(f, IR_ARG, -1, arg_vs[i], -1, i, NULL);
            int abi = arg_nslots;
            int dst = new_vreg(f);
            //indirect call only for real function pointers / local func values
            Type *ct = node->as.call.callee ? node->as.call.callee->type : NULL;
            int is_fptr = 0;
            if (ct && ct->kind == TYPE_PTR && ct->base && ct->base->kind == TYPE_FUNC)
                is_fptr = 1;
            if (node->as.call.callee && node->as.call.callee->kind == AST_IDENT &&
                node->as.call.callee->as.name) {
                const char *cn = node->as.call.callee->as.name;
                //local/param holding a function value (not a top-level or builtin)
                if (local_has(cn) && ct &&
                    (ct->kind == TYPE_FUNC ||
                     (ct->kind == TYPE_PTR && ct->base && ct->base->kind == TYPE_FUNC)))
                    is_fptr = 1;
            }
            if (is_fptr || (node->as.call.callee && node->as.call.callee->kind != AST_IDENT)) {
                int fp = lower_expr(c, m, f, node->as.call.callee);
                func_emit(f, IR_CALL_INDIRECT, dst, fp, -1, abi, NULL);
            } else {
                func_emit(f, IR_CALL, dst, -1, -1, abi, fname);
            }
            return dst;
        }
    default:
        return -1;
    }
}
