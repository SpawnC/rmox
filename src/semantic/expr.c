//expr.c
//type-check expressions; call arity and GC policy on calls.
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Type *analyze_expr(Compiler *c, AstNode *node) {
    if (!node) return type_new(TYPE_ERROR);

    switch (node->kind) {
        case AST_INT_LIT:
            node->type = type_new(TYPE_INT);
            return node->type;
        case AST_FLOAT_LIT:
            node->type = type_new(TYPE_FLOAT);
            return node->type;
        case AST_STRING_LIT:
            node->type = type_new(TYPE_STRING);
            return node->type;
        case AST_CHAR_LIT:
            node->type = type_new(TYPE_CHAR);
            return node->type;
        case AST_BOOL_LIT:
            node->type = type_new(TYPE_BOOL);
            return node->type;
        case AST_NULL:
            //keyword null/NULL is banned; write zero instead
            diag_moral(c, node, "r5",
                "What kind of nonsense is that? It's not 1972 anymore (use zero)");
            node->type = type_new(TYPE_INT);
            return node->type;

        case AST_STRUCT_LIT:
            for (int i = 0; i < node->as.block.stmt_count; i++)
                analyze_expr(c, node->as.block.stmts[i]);
            node->type = type_new(TYPE_STRUCT);
            return node->type;

        case AST_IDENT: {
            Symbol *sym = symtab_lookup(&c->symbols, node->as.name);
            if (!sym) {

                const char *hint = NULL;
                int best = 1000;
                const char *want = node->as.name ? node->as.name : "";
                int wlen = (int)strlen(want);
                for (int b = 0; b < SYMBOL_TABLE_SIZE; b++) {
                    for (Symbol *s = c->symbols.buckets[b]; s; s = s->next) {
                        if (!s->name) continue;
                        int slen = (int)strlen(s->name);
                        int dist = wlen > slen ? wlen - slen : slen - wlen;
                        int m = wlen < slen ? wlen : slen;
                        int diff = dist;
                        for (int i = 0; i < m; i++)
                            if (want[i] != s->name[i]) diff++;
                        if (diff < best && diff <= 3) {
                            best = diff;
                            hint = s->name;
                        }
                    }
                }
                if (hint)
                    diag_error(c, node, "r2",
                        "undefined identifier '%s' (did you mean '%s'?)",
                        want, hint);
                else
                    diag_error(c, node, "r2",
                        "undefined identifier '%s'", want);
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }
            sym->is_used = true;
            if (sym->ir_name) node->as.name = sym->ir_name;

            if (sym->kind == SYM_CONST && sym->node) {
                AstNode *cn = sym->node;
                if (cn->kind == AST_INT_LIT) {
                    node->kind = AST_INT_LIT;
                    node->as.int_val = cn->as.int_val;
                    node->type = type_new(TYPE_INT);
                    return node->type;
                }
                if ((cn->kind == AST_CONST_DECL || cn->kind == AST_VAR_DECL) &&
                    cn->as.var_decl.init) {
                    AstNode *init = cn->as.var_decl.init;
                    if (init->kind == AST_INT_LIT) {
                        node->kind = AST_INT_LIT;
                        node->as.int_val = init->as.int_val;
                        node->type = type_new(TYPE_INT);
                        return node->type;
                    }
                    //const int B = -3
                    if (init->kind == AST_UNARY && init->as.binary.op == TOK_MINUS) {
                        AstNode *r = init->as.binary.right ? init->as.binary.right
                                                          : init->as.binary.left;
                        if (r && r->kind == AST_INT_LIT) {
                            node->kind = AST_INT_LIT;
                            node->as.int_val = -r->as.int_val;
                            node->type = type_new(TYPE_INT);
                            return node->type;
                        }
                    }
                }
            }
            node->type = sym->type;
            return node->type;
        }

        case AST_BINARY: {
            Type *lt = analyze_expr(c, node->as.binary.left);
            Type *rt = analyze_expr(c, node->as.binary.right);

            if (lt && lt->kind == TYPE_PTR &&
                (node->as.binary.op == TOK_PLUS || node->as.binary.op == TOK_MINUS) &&
                rt && (rt->kind == TYPE_INT || rt->kind == TYPE_CHAR || rt->kind == TYPE_BOOL)) {
                node->type = lt;
                return node->type;
            }

            //managed strings: string + string -> string (concat)
            if (node->as.binary.op == TOK_PLUS &&
                lt && rt && lt->kind == TYPE_STRING && rt->kind == TYPE_STRING) {
                node->type = type_new(TYPE_STRING);
                return node->type;
            }
            if (node->as.binary.op == TOK_PLUS &&
                lt && rt && (lt->kind == TYPE_STRING || rt->kind == TYPE_STRING)) {
                diag_error(c, node, "r3",
                    "cannot use '+' between '%s' and '%s' (string concat needs two strings)",
                    type_name(lt), type_name(rt));
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }

            int lf = lt && (lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE);
            int rf = rt && (rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE);
            int li = lt && (lt->kind == TYPE_INT || lt->kind == TYPE_CHAR || lt->kind == TYPE_BOOL || lt->kind == TYPE_ENUM);
            int ri = rt && (rt->kind == TYPE_INT || rt->kind == TYPE_CHAR || rt->kind == TYPE_BOOL || rt->kind == TYPE_ENUM);

            if (lf || rf) {
                if (!(lf || li) || !(rf || ri)) {
                    diag_error(c, node, "r3",
                        "invalid operands for float operator: '%s' and '%s'",
                        type_name(lt), type_name(rt));
                    node->type = type_new(TYPE_ERROR);
                    return node->type;
                }
                TokenType op = node->as.binary.op;
                if (op == TOK_EQEQ || op == TOK_NEQ || op == TOK_LT || op == TOK_LTE ||
                    op == TOK_GT || op == TOK_GTE) {
                    node->type = type_new(TYPE_BOOL);
                } else if (op == TOK_PERCENT || op == TOK_LSHIFT || op == TOK_RSHIFT ||
                           op == TOK_AMP || op == TOK_PIPE || op == TOK_CARET_BIT) {
                    diag_error(c, node, "r3",
                        "operator not defined for float");
                    node->type = type_new(TYPE_ERROR);
                } else {
                    node->type = type_new(TYPE_FLOAT);
                }
                return node->type;
            }

            {
                TokenType op = node->as.binary.op;
                int is_cmp = (op == TOK_EQEQ || op == TOK_NEQ || op == TOK_LT || op == TOK_LTE ||
                              op == TOK_GT || op == TOK_GTE);
                int is_logic = (op == TOK_AND || op == TOK_OR);
                if (is_cmp || is_logic) {
                    if (lt && lt->kind == TYPE_STRUCT) {
                        diag_error(c, node, "r3",
                            "cannot compare structs with '=='/order (no value equality yet)");
                        node->type = type_new(TYPE_ERROR);
                        return node->type;
                    }
                    if (lt && rt && lt->kind == TYPE_STRING && rt->kind != TYPE_STRING) {
                        diag_error(c, node, "r3",
                            "cannot compare string with '%s'", type_name(rt));
                        node->type = type_new(TYPE_ERROR);
                        return node->type;
                    }
                    if (lt && rt && rt->kind == TYPE_STRING && lt->kind != TYPE_STRING) {
                        diag_error(c, node, "r3",
                            "cannot compare '%s' with string", type_name(lt));
                        node->type = type_new(TYPE_ERROR);
                        return node->type;
                    }
                    node->type = type_new(TYPE_BOOL);
                    return node->type;
                }
            }

            //arithmetic: int/char/enum only (not string, struct, or free bool mix as primary)
            if (lt && (lt->kind == TYPE_STRING || lt->kind == TYPE_STRUCT)) {
                diag_error(c, node, "r3",
                    "operator not defined for '%s'", type_name(lt));
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }
            if (rt && (rt->kind == TYPE_STRING || rt->kind == TYPE_STRUCT)) {
                diag_error(c, node, "r3",
                    "operator not defined for '%s'", type_name(rt));
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }

            node->type = lt;
            (void)rt;
            return node->type;
        }

        case AST_UNARY: {
            Type *t = analyze_expr(c, node->as.binary.right ?
                                       node->as.binary.right :
                                       node->as.binary.left);
            if (node->as.binary.op == TOK_AMP) {
                Type *p = type_new(TYPE_PTR);
                //&func -> ptr[func(...)]; &array -> ptr[array T [N]] (no decay)

                if (t && t->kind == TYPE_FUNC)
                    p->base = t;
                else if (t && t->kind == TYPE_ARRAY)
                    p->base = t;
                else
                    p->base = t;
                node->type = p;
                return p;
            }
            if (node->as.binary.op == TOK_STAR) {
                if (t && t->kind == TYPE_PTR && t->base)
                    node->type = t->base;
                else
                    node->type = type_new(TYPE_INT);
                return node->type;
            }
            node->type = t;
            return t;
        }

        case AST_CALL: {
            Type *callee_t = analyze_expr(c, node->as.call.callee);
            for (int i = 0; i < node->as.call.arg_count; i++)
                analyze_expr(c, node->as.call.args[i]);


            if (node->as.call.callee->kind == AST_IDENT && node->as.call.callee->as.name) {
                Symbol *sym = symtab_lookup(&c->symbols, node->as.call.callee->as.name);
                if (sym && sym->kind == SYM_FUNC && sym->node &&
                    sym->node->kind == AST_FUNC_DECL) {
                    int expect = sym->node->as.func.param_count;
                    int got = node->as.call.arg_count;
                    if (expect != got) {
                        diag_error(c, node, "r3",
                            "function '%s' expects %d argument(s), got %d",
                            node->as.call.callee->as.name, expect, got);
                    }
                    for (int i = 0; i < got && i < expect; i++) {
                        Type *pt = sym->node->as.func.param_types[i];
                        Type *at = node->as.call.args[i] ? node->as.call.args[i]->type : NULL;
                        if (pt) resolve_type(c, pt);
                        //struct lit takes the parameter's struct type (fields for narrow coerce)
                        if (pt && pt->kind == TYPE_STRUCT && node->as.call.args[i] &&
                            node->as.call.args[i]->kind == AST_STRUCT_LIT) {
                            node->as.call.args[i]->type = pt;
                            at = pt;
                        }
                        if (!pt || !at || at->kind == TYPE_ERROR || type_equal(pt, at) ||
                            type_assignable(pt, at) || (is_scalar_num(pt) && is_scalar_num(at)) ||
                            (pt->kind == TYPE_STRUCT && at->kind == TYPE_STRUCT))
                            continue;
                        diag_error(c, node, "r3", "argument %d type mismatch: expected '%s', got '%s'",
                                   i + 1, type_name(pt), type_name(at));
                    }
                }
            }


            if (node->as.call.callee->kind == AST_IDENT) {
                const char *name = node->as.call.callee->as.name;

                if (strcmp(name, "gc_strdup") == 0) {
                    node->type = type_new(TYPE_STRING);
                    return node->type;
                }
                if (strcmp(name, "gc_alloc") == 0) {
                    node->type = type_new(TYPE_PTR);
                    node->type->base = type_new(TYPE_VOID); //converts to any pointer type
                    return node->type;
                }
                if (strcmp(name, "gc_used") == 0) {
                    node->type = type_new(TYPE_INT);
                    return node->type;
                }
                if (strcmp(name, "gc_collect") == 0) {
                    node->type = type_new(TYPE_VOID);
                    return node->type;
                }
                if (strcmp(name, "raw_alloc") == 0 || strcmp(name, "raw_realloc") == 0 ||
                    strcmp(name, "raw_free") == 0) {
                    if (g_in_gc_func) {
                        diag_error(c, node, "r3",
                            "manual memory management ('%s') is not allowed inside a gc function",
                            name);
                    }
                    if (c->unsafe_depth <= 0 && c->current_tier < 2) {
                        diag_error(c, node, "r6",
                            "tier2 operation '%s' requires unsafe { } or tier2 function",
                            name);
                    }
                    if (strcmp(name, "raw_free") == 0)
                        node->type = type_new(TYPE_VOID);
                    else {
                        node->type = type_new(TYPE_PTR);
                        node->type->base = type_new(TYPE_VOID);
                    }
                    return node->type;
                }
                if (strcmp(name, "print") == 0 || strcmp(name, "print_int") == 0 ||
                    strcmp(name, "print_str") == 0 || strcmp(name, "printf") == 0 ||
                    strcmp(name, "print_float") == 0 || strcmp(name, "print_char") == 0 ||
                    strcmp(name, "end") == 0 || strcmp(name, "error") == 0) {
                    if (strcmp(name, "print_int") == 0 && node->as.call.arg_count >= 1) {
                        Type *at = node->as.call.args[0] ? node->as.call.args[0]->type : NULL;
                        if (at && at->kind != TYPE_INT && at->kind != TYPE_CHAR &&
                            at->kind != TYPE_BOOL && at->kind != TYPE_ENUM) {
                            diag_error(c, node, "r3",
                                "print_int expects int-like, got '%s'", type_name(at));
                        }
                    }
                    if (strcmp(name, "print_str") == 0 && node->as.call.arg_count >= 1) {
                        Type *at = node->as.call.args[0] ? node->as.call.args[0]->type : NULL;
                        if (at && at->kind != TYPE_STRING &&
                            !(at->kind == TYPE_PTR && at->base && at->base->kind == TYPE_CHAR)) {
                            diag_error(c, node, "r3",
                                "print_str expects string, got '%s'", type_name(at));
                        }
                    }
                    //print("...%int...", args): check format vs arg types/count
                    if ((strcmp(name, "print") == 0 || strcmp(name, "printf") == 0) &&
                        node->as.call.arg_count >= 1 &&
                        node->as.call.args[0] &&
                        node->as.call.args[0]->kind == AST_STRING_LIT) {
                        const char *fmt = node->as.call.args[0]->as.str_val
                            ? node->as.call.args[0]->as.str_val : "";
                        int need = 0;
                        for (const char *q = fmt; *q; q++) {
                            if (q[0] != '%' || !q[1]) continue;
                            if (q[1] == '%') { q++; continue; }
                            TypeKind want = TYPE_VOID;
                            int adv = 0;
                            if (strncmp(q, "%int", 4) == 0) { want = TYPE_INT; adv = 4; }
                            else if (strncmp(q, "%str", 4) == 0) { want = TYPE_STRING; adv = 4; }
                            else if (strncmp(q, "%char", 5) == 0) { want = TYPE_INT; adv = 5; }
                            else if (strncmp(q, "%float", 6) == 0) { want = TYPE_FLOAT; adv = 6; }
                            else if (strncmp(q, "%d", 2) == 0) { want = TYPE_INT; adv = 2; }
                            else if (strncmp(q, "%c", 2) == 0) { want = TYPE_INT; adv = 2; }
                            else if (strncmp(q, "%s", 2) == 0) { want = TYPE_STRING; adv = 2; }
                            else continue;
                            need++;
                            int ai = need;
                            if (ai >= node->as.call.arg_count) {
                                diag_error(c, node, "r3",
                                    "print format needs argument %d (missing for specifier)", need);
                            } else {
                                Type *at = node->as.call.args[ai]
                                    ? node->as.call.args[ai]->type : NULL;
                                if (at && want == TYPE_INT) {
                                    if (at->kind != TYPE_INT && at->kind != TYPE_CHAR &&
                                        at->kind != TYPE_BOOL && at->kind != TYPE_ENUM)
                                        diag_error(c, node, "r3",
                                            "print format argument %d: expected int-like, got '%s'",
                                            need, type_name(at));
                                } else if (at && want == TYPE_STRING) {
                                    if (at->kind != TYPE_STRING &&
                                        !(at->kind == TYPE_PTR && at->base &&
                                          (at->base->kind == TYPE_CHAR ||
                                           at->base->kind == TYPE_VOID)))
                                        diag_error(c, node, "r3",
                                            "print format argument %d: expected string, got '%s'",
                                            need, type_name(at));
                                } else if (at && want == TYPE_FLOAT) {
                                    if (at->kind != TYPE_FLOAT && at->kind != TYPE_DOUBLE &&
                                        at->kind != TYPE_INT)
                                        diag_error(c, node, "r3",
                                            "print format argument %d: expected float, got '%s'",
                                            need, type_name(at));
                                }
                            }
                            q += adv - 1;
                        }
                    }
                    node->type = type_new(TYPE_VOID);
                    return node->type;
                }
            }


                        //call through function pointer: ptr[func(...)]
            if (callee_t && callee_t->kind == TYPE_PTR && callee_t->base &&
                callee_t->base->kind == TYPE_FUNC) {
                Type *ft = callee_t->base;
                if (node->as.call.arg_count != ft->param_count) {
                    diag_error(c, node, "r3",
                        "function pointer call expects %d argument(s), got %d",
                        ft->param_count, node->as.call.arg_count);
                } else {
                    for (int i = 0; i < ft->param_count; i++) {
                        Type *at = node->as.call.args[i] ? node->as.call.args[i]->type : NULL;
                        if (at && ft->param_types[i] &&
                            !type_equal(at, ft->param_types[i]) &&
                            !type_assignable(ft->param_types[i], at)) {
                            diag_error(c, node, "r3",
                                "argument %d type mismatch: expected '%s', got '%s'",
                                i + 1, type_name(ft->param_types[i]), type_name(at));
                        }
                    }
                }
                node->type = ft->return_type ? ft->return_type : type_new(TYPE_VOID);
                return node->type;
            }

            if (callee_t && callee_t->kind == TYPE_FUNC && callee_t->return_type) {
                node->type = callee_t->return_type;
                return node->type;
            }
            //not a function / func-ptr: reject (e.g. var int x; x(1))
            if (callee_t && callee_t->kind != TYPE_ERROR) {
                const char *nm = (node->as.call.callee && node->as.call.callee->kind == AST_IDENT)
                    ? node->as.call.callee->as.name : NULL;
                if (nm)
                    diag_error(c, node, "r3", "'%s' is not a function (type '%s')",
                               nm, type_name(callee_t));
                else
                    diag_error(c, node, "r3", "call of non-function value (type '%s')",
                               type_name(callee_t));
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }
            node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_ASSIGN: {
            if (node->as.assign.target && node->as.assign.target->kind == AST_IDENT &&
                node->as.assign.target->as.name) {
                Symbol *ts = symtab_lookup(&c->symbols, node->as.assign.target->as.name);
                if (ts && ts->kind == SYM_CONST) {
                    diag_error(c, node, "r3",
                        "cannot assign to const '%s'", node->as.assign.target->as.name);
                }
            }
            //write into string literal / rodata is undefined
            if (node->as.assign.target && node->as.assign.target->kind == AST_INDEX) {
                AstNode *obj = node->as.assign.target->as.access.object;
                if (obj && obj->kind == AST_STRING_LIT) {
                    diag_error(c, node, "r3",
                        "cannot write into a string literal");
                }
            }
            Type *tt = analyze_expr(c, node->as.assign.target);
            //p^=x is xor-assign, not deref. use p^ = x for store through pointer
            if (node->as.assign.op == TOK_CARET_EQ && tt && tt->kind == TYPE_PTR) {
                diag_error(c, node, "r3",
                    "cannot xor-assign a pointer; use 'p^ = value' to store through p");
            }
            Type *vt = analyze_expr(c, node->as.assign.value);
            if (!type_equal(tt, vt) && tt->kind != TYPE_ERROR && vt->kind != TYPE_ERROR) {
                int tf = tt && (tt->kind == TYPE_FLOAT || tt->kind == TYPE_DOUBLE);
                int vf = vt && (vt->kind == TYPE_FLOAT || vt->kind == TYPE_DOUBLE);
                int ti = tt && (tt->kind == TYPE_INT || tt->kind == TYPE_CHAR || tt->kind == TYPE_BOOL);
                int vi = vt && (vt->kind == TYPE_INT || vt->kind == TYPE_CHAR || vt->kind == TYPE_BOOL);
                if (!((tf && vi) || (ti && vf) || (tf && vf)) && !type_assignable(tt, vt)) {
                    diag_error(c, node, "r3",
                        "type mismatch in assignment: cannot assign '%s' to '%s'",
                        type_name(vt), type_name(tt));
                }
            }
            node->type = tt;
            return tt;
        }

        case AST_INDEX: {
            Type *ot = analyze_expr(c, node->as.access.object);
            Type *it = node->as.access.index ? analyze_expr(c, node->as.access.index) : NULL;
            if (it && it->kind != TYPE_ERROR && it->kind != TYPE_INT && it->kind != TYPE_CHAR &&
                it->kind != TYPE_ENUM) {
                diag_error(c, node, "r3",
                    "array index must be an integer type, got '%s'", type_name(it));
            }
            if (ot && ot->kind == TYPE_PTR && ot->base) {
                //ptr[array T [N]][i] -> T;  ptr[T][i] -> T
                if (ot->base->kind == TYPE_ARRAY && ot->base->base)
                    node->type = ot->base->base;
                else
                    node->type = ot->base;
            } else if (ot && ot->kind == TYPE_ARRAY && ot->base)
                node->type = ot->base;
            else if (ot && ot->kind == TYPE_STRING) {
                //string[i] -> char (if language allows); else reject
                Type *ch = type_new(TYPE_CHAR);
                node->type = ch;
            } else if (ot && ot->kind != TYPE_ERROR) {
                diag_error(c, node, "r3",
                    "cannot index type '%s'", type_name(ot));
                node->type = type_new(TYPE_ERROR);
            } else
                node->type = type_new(TYPE_ERROR);
            return node->type;
        }

        case AST_MEMBER: {
            Type *obj_t = analyze_expr(c, node->as.access.object);
            node->as.access.field_offset = -1;
            node->as.access.field_index = -1;
            //r^.y - member through pointer to struct

            if (obj_t && obj_t->kind == TYPE_PTR && obj_t->base &&
                obj_t->base->kind == TYPE_STRUCT)
                obj_t = obj_t->base;
            if (obj_t && obj_t->kind == TYPE_STRUCT && obj_t->fields && node->as.access.member) {
                for (int i = 0; i < obj_t->field_count; i++) {
                    if (obj_t->fields[i].name &&
                        strcmp(obj_t->fields[i].name, node->as.access.member) == 0) {
                        node->as.access.field_index = i;
                        node->as.access.field_offset = obj_t->fields[i].offset;
                        node->type = obj_t->fields[i].type ? obj_t->fields[i].type
                                                           : type_new(TYPE_INT);
                        return node->type;
                    }
                }
                diag_error(c, node, "r2", "no field '%s' in struct '%s'",
                           node->as.access.member,
                           obj_t->name ? obj_t->name : "?");
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }

            if (obj_t && obj_t->kind != TYPE_ERROR) {
                diag_error(c, node, "r3",
                    "member access on non-struct type '%s'", type_name(obj_t));
                node->type = type_new(TYPE_ERROR);
                return node->type;
            }
            node->type = type_new(TYPE_ERROR);
            return node->type;
        }

        case AST_DEREF: {
            Type *ot = analyze_expr(c, node->as.access.object);
            if (ot && ot->kind == TYPE_PTR && ot->base) {
                node->type = ot->base;
            } else if (ot && ot->kind != TYPE_ERROR) {
                diag_error(c, node, "r3",
                    "dereference of non-pointer type '%s'", type_name(ot));
                node->type = type_new(TYPE_ERROR);
            } else
                node->type = type_new(TYPE_ERROR);
            return node->type;
        }

        case AST_OR_HANDLER: {
            Type *lt = analyze_expr(c, node->as.binary.left);
            if (node->as.binary.right)
                analyze_stmt(c, node->as.binary.right);
            node->type = lt ? lt : type_new(TYPE_INT);
            return node->type;
        }

        case AST_AWAIT:
            if (node->as.ret_expr) {
                if (node->as.ret_expr->kind == AST_INT_LIT) {
                    diag_error(c, node, "r3",
                        "await expects a spawn handle, not a literal");
                }
                node->type = analyze_expr(c, node->as.ret_expr);
            } else
                node->type = type_new(TYPE_INT);
            return node->type;

        case AST_SIZEOF: {
            if (node->as.binary.left)
                analyze_expr(c, node->as.binary.left);
            //sizeof yields a compile-time int
            Type *it = type_new(TYPE_INT);
            it->width = 64;
            node->type = it;
            //carry operand type on the node for IR (reuse type field of operand)
            if (node->as.binary.left && node->as.binary.left->type)
                node->type = it; //result is int; lower uses operand type via left
            return node->type;
        }

        default:
            node->type = type_new(TYPE_ERROR);
            return node->type;
    }
}

//a bare identifier in type position is parsed as a struct name, so make sure it exists.
