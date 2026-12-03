//semantic.c
#include "compiler.h"


Type *type_new(TypeKind kind) {
    Type *t = xmalloc(sizeof(Type));
    memset(t, 0, sizeof(Type));
    t->kind = kind;
    return t;
}

bool type_equal(Type *a, Type *b) {
    if (!a || !b) return false;

    if ((a->kind == TYPE_ENUM && b->kind == TYPE_INT) ||
        (a->kind == TYPE_INT && b->kind == TYPE_ENUM))
        return true;
    if (a->kind != b->kind) return false;
    switch (a->kind) {
        case TYPE_PTR:
            return true;
        case TYPE_ARRAY:
            return type_equal(a->base, b->base);
        case TYPE_DICT:
            return type_equal(a->key_type, b->key_type) &&
                   type_equal(a->val_type, b->val_type);
        default:
            return true;
    }
}

const char *type_name(Type *t) {
    if (!t) return "<null>";
    switch (t->kind) {
        case TYPE_VOID:   return "void";
        case TYPE_INT:    return "int";
        case TYPE_DOUBLE: return "double";
        case TYPE_FLOAT:  return "float";
        case TYPE_CHAR:   return "char";
        case TYPE_BOOL:   return "bool";
        case TYPE_STRING: return "string";
        case TYPE_PTR:    return "ptr";
        case TYPE_ARRAY:  return "array";
        case TYPE_STRUCT: return t->name ? t->name : "struct";
        case TYPE_ENUM:   return t->name ? t->name : "enum";
        case TYPE_DICT:   return "dict";
        case TYPE_FUNC:   return "func";
        case TYPE_AUTO:   return "auto";
        case TYPE_ERROR:  return "<error>";
    }
    return "<unknown>";
}


static unsigned hash_str(const char *s) {
    unsigned h = 5381;
    while (*s) h = ((h << 5) + h) + (unsigned char)*s++;
    return h;
}

static void symtab_init(SymbolTable *st) {
    memset(st, 0, sizeof(*st));
    st->depth = 0;
}

static void symtab_push(SymbolTable *st) {
    st->depth++;
}

static void symtab_pop(SymbolTable *st) {

    int leaving = st->depth;
    for (int i = 0; i < SYMBOL_TABLE_SIZE; i++) {
        Symbol **pp = &st->buckets[i];
        while (*pp) {
            if ((*pp)->scope_depth == leaving) {
                Symbol *dead = *pp;
                *pp = dead->next;
                free(dead->name);
                free(dead);
            } else {
                pp = &(*pp)->next;
            }
        }
    }
    st->depth--;
    if (st->depth < 0) st->depth = 0;
}

static Symbol *symtab_lookup(SymbolTable *st, const char *name) {
    unsigned h = hash_str(name) % SYMBOL_TABLE_SIZE;
    Symbol *best = NULL;
    for (Symbol *s = st->buckets[h]; s; s = s->next) {
        if (strcmp(s->name, name) == 0 && s->scope_depth <= st->depth) {
            if (!best || s->scope_depth > best->scope_depth)
                best = s;
        }
    }
    return best;
}

static Symbol *symtab_insert(Compiler *c, SymbolTable *st, const char *name,
                             SymbolKind kind, Type *type, AstNode *node) {
    unsigned h = hash_str(name) % SYMBOL_TABLE_SIZE;


    for (Symbol *s = st->buckets[h]; s; s = s->next) {
        if (strcmp(s->name, name) == 0 && s->scope_depth == st->depth) {
            error_at_node(c, node, "redefinition of '%s'", name);
            return NULL;
        }
    }

    Symbol *sym = xmalloc(sizeof(Symbol));
    memset(sym, 0, sizeof(Symbol));
    sym->kind = kind;
    sym->name = strndup_own(name, strlen(name));
    sym->type = type;
    sym->node = node;
    sym->scope_depth = st->depth;
    sym->is_used = false;
    sym->is_exported = false;
    sym->next = st->buckets[h];
    st->buckets[h] = sym;
    return sym;
}


static Type *analyze_expr(Compiler *c, AstNode *node);
static void  analyze_stmt(Compiler *c, AstNode *node);

static Type *analyze_expr(Compiler *c, AstNode *node) {
    if (!node) return type_new(TYPE_ERROR);

    switch (node->kind) {
        case AST_INT_LIT:
            node->type = type_new(TYPE_INT);
            return node->type;
        case AST_FLOAT_LIT:
            node->type = type_new(TYPE_DOUBLE);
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
            node->type = type_new(TYPE_PTR);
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

            if (sym->kind == SYM_CONST && sym->node && sym->node->kind == AST_INT_LIT) {
                node->kind = AST_INT_LIT;
                node->as.int_val = sym->node->as.int_val;
                node->type = type_new(TYPE_INT);
                return node->type;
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
                }
            }


            if (node->as.call.callee->kind == AST_IDENT) {
                const char *name = node->as.call.callee->as.name;

                if (strcmp(name, "raw_alloc") == 0 || strcmp(name, "raw_realloc") == 0 ||
                    strcmp(name, "raw_free") == 0) {
                    if (c->unsafe_depth <= 0 && c->current_tier < 2) {
                        diag_error(c, node, "r6",
                            "tier2 operation '%s' requires unsafe { } or tier2 function",
                            name);
                    }
                    if (strcmp(name, "raw_free") == 0)
                        node->type = type_new(TYPE_VOID);
                    else
                        node->type = type_new(TYPE_PTR);
                    return node->type;
                }
                if (strcmp(name, "print") == 0 || strcmp(name, "print_int") == 0 ||
                    strcmp(name, "print_str") == 0 || strcmp(name, "printf") == 0 ||
                    strcmp(name, "end") == 0 || strcmp(name, "error") == 0) {
                    node->type = type_new(TYPE_VOID);
                    return node->type;
                }
            }


            if (callee_t && callee_t->kind == TYPE_FUNC && callee_t->return_type)
                node->type = callee_t->return_type;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_ASSIGN: {
            Type *tt = analyze_expr(c, node->as.assign.target);
            Type *vt = analyze_expr(c, node->as.assign.value);
            if (!type_equal(tt, vt) && tt->kind != TYPE_ERROR && vt->kind != TYPE_ERROR) {
                diag_error(c, node, "r3", "type mismatch in assignment");
            }
            node->type = tt;
            return tt;
        }

        case AST_INDEX: {
            Type *ot = analyze_expr(c, node->as.access.object);
            if (node->as.access.index)
                analyze_expr(c, node->as.access.index);
            if (ot && ot->kind == TYPE_PTR && ot->base)
                node->type = ot->base;
            else if (ot && ot->kind == TYPE_ARRAY && ot->base)
                node->type = ot->base;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_MEMBER: {
            Type *obj_t = analyze_expr(c, node->as.access.object);
            node->as.access.field_offset = -1;
            node->as.access.field_index = -1;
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
            }

            node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_DEREF:
            analyze_expr(c, node->as.access.object);
            node->type = type_new(TYPE_INT);
            return node->type;

        case AST_OR_HANDLER: {
            Type *lt = analyze_expr(c, node->as.binary.left);
            if (node->as.binary.right)
                analyze_stmt(c, node->as.binary.right);
            node->type = lt ? lt : type_new(TYPE_INT);
            return node->type;
        }

        case AST_AWAIT:
            if (node->as.ret_expr)
                node->type = analyze_expr(c, node->as.ret_expr);
            else
                node->type = type_new(TYPE_INT);
            return node->type;

        default:
            node->type = type_new(TYPE_ERROR);
            return node->type;
    }
}

static void analyze_stmt(Compiler *c, AstNode *node) {
    if (!node) return;

    switch (node->kind) {
        case AST_VAR_DECL:
        case AST_CONST_DECL: {
            Type *ty = node->as.var_decl.decl_type;

            if (ty && ty->kind == TYPE_STRUCT && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type && st->type->kind == TYPE_STRUCT)
                    ty = st->type;
            } else if (ty && ty->kind == TYPE_ENUM && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type) ty = st->type;
            } else if (ty && ty->name) {

                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->kind == SYM_TYPEDEF && st->type)
                    ty = st->type;
            }
            node->as.var_decl.decl_type = ty;

            if (ty && ty->kind == TYPE_AUTO && node->as.var_decl.init) {
                ty = analyze_expr(c, node->as.var_decl.init);
                node->as.var_decl.decl_type = ty;
            } else if (node->as.var_decl.init) {
                Type *it = analyze_expr(c, node->as.var_decl.init);
                if (ty && it && ty->kind != TYPE_AUTO && ty->kind != TYPE_ERROR &&
                    it->kind != TYPE_ERROR && !type_equal(ty, it)) {
                    if (ty->kind != TYPE_PTR && it->kind != TYPE_PTR &&
                        ty->kind != TYPE_STRUCT && it->kind != TYPE_STRUCT) {
                        diag_error(c, node, "r3", "initializer type mismatch");
                    }
                }
            }
            if (!ty) ty = type_new(TYPE_INT);
            symtab_insert(c, &c->symbols, node->as.var_decl.name,
                          node->as.var_decl.is_const ? SYM_CONST : SYM_VAR,
                          ty, node);
            break;
        }

        case AST_FUNC_DECL: {
            Type *ft = type_new(TYPE_FUNC);
            ft->return_type = node->as.func.return_type ?
                              node->as.func.return_type : type_new(TYPE_VOID);
            ft->param_count = node->as.func.param_count;
            ft->param_types = node->as.func.param_types;
            symtab_insert(c, &c->symbols, node->as.func.name, SYM_FUNC, ft, node);

            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.func.param_count; i++) {
                symtab_insert(c, &c->symbols,
                              node->as.func.param_names[i],
                              SYM_VAR,
                              node->as.func.param_types[i],
                              node);
            }
            int saved_tier = c->current_tier;
            c->current_tier = node->as.func.tier;
            c->current_func_return = ft->return_type;
            analyze_stmt(c, node->as.func.body);
            c->current_func_return = NULL;
            c->current_tier = saved_tier;
            symtab_pop(&c->symbols);
            break;
        }

        case AST_BLOCK:
            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.block.stmt_count; i++)
                analyze_stmt(c, node->as.block.stmts[i]);

            for (int bi = 0; bi < SYMBOL_TABLE_SIZE; bi++) {
                for (Symbol *s = c->symbols.buckets[bi]; s; s = s->next) {
                    if (s->scope_depth != c->symbols.depth) continue;
                    if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
                    if (s->is_used || !s->name || s->name[0] == '_') continue;
                    fprintf(stderr, "%s:%d:%d: warning (r7): unused variable '%s'\n",
                            c->filename ? c->filename : "<source>",
                            s->node ? s->node->line : 0,
                            s->node ? s->node->col : 0,
                            s->name);
                }
            }
            symtab_pop(&c->symbols);
            break;

        case AST_IF:
            analyze_expr(c, node->as.if_stmt.cond);
            analyze_stmt(c, node->as.if_stmt.then_body);
            analyze_stmt(c, node->as.if_stmt.else_body);
            break;

        case AST_WHILE:
            analyze_expr(c, node->as.while_stmt.cond);
            analyze_stmt(c, node->as.while_stmt.body);
            break;

        case AST_FOR:
            analyze_stmt(c, node->as.for_stmt.init);
            if (node->as.for_stmt.cond) analyze_expr(c, node->as.for_stmt.cond);
            if (node->as.for_stmt.step) analyze_expr(c, node->as.for_stmt.step);
            analyze_stmt(c, node->as.for_stmt.body);
            break;

        case AST_FOR_IN:
            analyze_expr(c, node->as.for_in.iterable);
            if (node->as.for_in.var_name) {
                Type *ty = node->as.for_in.var_type ? node->as.for_in.var_type : type_new(TYPE_INT);
                symtab_insert(c, &c->symbols, node->as.for_in.var_name, SYM_VAR, ty, node);
            }
            analyze_stmt(c, node->as.for_in.body);
            break;

        case AST_SWITCH:
            if (node->as.switch_stmt.cond)
                analyze_expr(c, node->as.switch_stmt.cond);
            for (int i = 0; i < node->as.switch_stmt.case_count; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                if (!cs) continue;
                if (cs->as.case_stmt.value)
                    analyze_expr(c, cs->as.case_stmt.value);
                if (cs->as.case_stmt.body)
                    analyze_stmt(c, cs->as.case_stmt.body);
            }
            if (node->as.switch_stmt.default_body)
                analyze_stmt(c, node->as.switch_stmt.default_body);
            break;

        case AST_STRUCT_DECL:
            if (node->as.struct_decl.name) {
                Type *t = type_new(TYPE_STRUCT);
                t->name = node->as.struct_decl.name;
                t->field_count = node->as.struct_decl.field_count;
                if (t->field_count > 0) {
                    t->fields = xmalloc(sizeof(StructField) * (size_t)t->field_count);
                    int offset = 0;
                    for (int i = 0; i < t->field_count; i++) {
                        StructField *src = &node->as.struct_decl.fields[i];
                        t->fields[i].name = src->name;
                        t->fields[i].type = src->type ? src->type : type_new(TYPE_INT);
                        t->fields[i].offset = offset;

                        offset += 8;
                        src->offset = t->fields[i].offset;
                    }
                }
                symtab_insert(c, &c->symbols, node->as.struct_decl.name, SYM_STRUCT, t, node);
            }
            break;

        case AST_ENUM_DECL:
            if (node->as.enum_decl.name) {
                Type *t = type_new(TYPE_ENUM);
                t->name = node->as.enum_decl.name;
                symtab_insert(c, &c->symbols, node->as.enum_decl.name, SYM_ENUM, t, node);

                for (int i = 0; i < node->as.enum_decl.variant_count; i++) {
                  б->type = callee_t->return_type;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_ASSIGN: {
            Type *tt = analyze_expr(c, node->as.assign.target);
            Type *vt = analyze_expr(c, node->as.assign.value);
            if (!type_equal(tt, vt) && tt->kind != TYPE_ERROR && vt->kind != TYPE_ERROR) {
                diag_error(c, node, "r3", "type mismatch in assignment");
            }
            node->type = tt;
            return tt;
        }

        case AST_INDEX: {
            Type *ot = analyze_expr(c, node->as.access.object);
            if (node->as.access.index)
                analyze_expr(c, node->as.access.index);
            if (ot && ot->kind == TYPE_PTR && ot->base)
                node->type = ot->base;
            else if (ot && ot->kind == TYPE_ARRAY && ot->base)
                node->type = ot->base;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_MEMBER: {
            Type *obj_t = analyze_expr(c, node->as.access.object);
            node->as.access.field_offset = -1;
            node->as.access.field_index = -1;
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
            }

            node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_DEREF:
            analyze_expr(c, node->as.access.object);
            node->type = type_new(TYPE_INT);
            return node->type;

        case AST_OR_HANDLER: {
            Type *lt = analyze_expr(c, node->as.binary.left);
            if (node->as.binary.right)
                analyze_stmt(c, node->as.binary.right);
            node->type = lt ? lt : type_new(TYPE_INT);
            return node->type;
        }

        case AST_AWAIT:
            if (node->as.ret_expr)
                node->type = analyze_expr(c, node->as.ret_expr);
            else
                node->type = type_new(TYPE_INT);
            return node->type;

        default:
            node->type = type_new(TYPE_ERROR);
            return node->type;
    }
}

static void analyze_stmt(Compiler *c, AstNode *node) {
    if (!node) return;

    switch (node->kind) {
        case AST_VAR_DECL:
        case AST_CONST_DECL: {
            Type *ty = node->as.var_decl.decl_type;

            if (ty && ty->kind == TYPE_STRUCT && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type && st->type->kind == TYPE_STRUCT)
                    ty = st->type;
            } else if (ty && ty->kind == TYPE_ENUM && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type) ty = st->type;
            } else if (ty && ty->name) {

                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->kind == SYM_TYPEDEF && st->type)
                    ty = st->type;
            }
            node->as.var_decl.decl_type = ty;

            if (ty && ty->kind == TYPE_AUTO && node->as.var_decl.init) {
                ty = analyze_expr(c, node->as.var_decl.init);
                node->as.var_decl.decl_type = ty;
            } else if (node->as.var_decl.init) {
                Type *it = analyze_expr(c, node->as.var_decl.init);
                if (ty && it && ty->kind != TYPE_AUTO && ty->kind != TYPE_ERROR &&
                    it->kind != TYPE_ERROR && !type_equal(ty, it)) {
                    if (ty->kind != TYPE_PTR && it->kind != TYPE_PTR &&
                        ty->kind != TYPE_STRUCT && it->kind != TYPE_STRUCT) {
                        diag_error(c, node, "r3", "initializer type mismatch");
                    }
                }
            }
            if (!ty) ty = type_new(TYPE_INT);
            symtab_insert(c, &c->symbols, node->as.var_decl.name,
                          node->as.var_decl.is_const ? SYM_CONST : SYM_VAR,
                          ty, node);
            break;
        }

        case AST_FUNC_DECL: {
            Type *ft = type_new(TYPE_FUNC);
            ft->return_type = node->as.func.return_type ?
                              node->as.func.return_type : type_new(TYPE_VOID);
            ft->param_count = node->as.func.param_count;
            ft->param_types = node->as.func.param_types;
            symtab_insert(c, &c->symbols, node->as.func.name, SYM_FUNC, ft, node);

            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.func.param_count; i++) {
                symtab_insert(c, &c->symbols,
                              node->as.func.param_names[i],
                              SYM_VAR,
                              node->as.func.param_types[i],
                              node);
            }
            int saved_tier = c->current_tier;
            c->current_tier = node->as.func.tier;
            c->current_func_return = ft->return_type;
            analyze_stmt(c, node->as.func.body);
            c->current_func_return = NULL;
            c->current_tier = saved_tier;
            symtab_pop(&c->symbols);
            break;
        }

        case AST_BLOCK:
            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.block.stmt_count; i++)
                analyze_stmt(c, node->as.block.stmts[i]);

            for (int bi = 0; bi < SYMBOL_TABLE_SIZE; bi++) {
                for (Symbol *s = c->symbols.buckets[bi]; s; s = s->next) {
                    if (s->scope_depth != c->symbols.depth) continue;
                    if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
                    if (s->is_used || !s->name || s->name[0] == '_') continue;
                    fprintf(stderr, "%s:%d:%d: warning (r7): unused variable '%s'\n",
                            c->filename ? c->filename : "<source>",
                            s->node ? s->node->line : 0,
                            s->node ? s->node->col : 0,
                            s->name);
                }
            }
            symtab_pop(&c->symbols);
            break;

        case AST_IF:
            analyze_expr(c, node->as.if_stmt.cond);
            analyze_stmt(c, node->as.if_stmt.then_body);
            analyze_stmt(c, node->as.if_stmt.else_body);
            break;

        case AST_WHILE:
            analyze_expr(c, node->as.while_stmt.cond);
            analyze_stmt(c, node->as.while_stmt.body);
            break;

        case AST_FOR:
            analyze_stmt(c, node->as.for_stmt.init);
            if (node->as.for_stmt.cond) analyze_expr(c, node->as.for_stmt.cond);
            if (node->as.for_stmt.step) analyze_expr(c, node->as.for_stmt.step);
            analyze_stmt(c, node->as.for_stmt.body);
            break;

        case AST_FOR_IN:
            analyze_expr(c, node->as.for_in.iterable);
            if (node->as.for_in.var_name) {
                Type *ty = node->as.for_in.var_type ? node->as.for_in.var_type : type_new(TYPE_INT);
                symtab_insert(c, &c->symbols, node->as.for_in.var_name, SYM_VAR, ty, node);
            }
            analyze_stmt(c, node->as.for_in.body);
            break;

        case AST_SWITCH:
            if (node->as.switch_stmt.cond)
                analyze_expr(c, node->as.switch_stmt.cond);
            for (int i = 0; i < node->as.switch_stmt.case_count; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                if (!cs) continue;
                if (cs->as.case_stmt.value)
                    analyze_expr(c, cs->as.case_stmt.value);
                if (cs->as.case_stmt.body)
                    analyze_stmt(c, cs->as.case_stmt.body);
            }
            if (node->as.switch_stmt.default_body)
                analyze_stmt(c, node->as.switch_stmt.default_body);
            break;

        case AST_STRUCT_DECL:
            if (node->as.struct_decl.name) {
                Type *t = type_new(TYPE_STRUCT);
                t->name = node->as.struct_decl.name;
                t->field_count = node->as.struct_decl.field_count;
                if (t->field_count > 0) {
                    t->fields = xmalloc(sizeof(StructField) * (size_t)t->field_count);
                    int offset = 0;
                    for (int i = 0; i < t->field_count; i++) {
                        StructField *src = &node->as.struct_decl.fields[i];
                        t->fields[i].name = src->name;
                        t->fields[i].type = src->type ? src->type : type_new(TYPE_INT);
                        t->fields[i].offset = offset;

                        offset += 8;
                        src->offset = t->fields[i].offset;
                    }
                }
                symtab_insert(c, &c->symbols, node->as.struct_decl.name, SYM_STRUCT, t, node);
            }
            break;

        case AST_ENUM_DECL:
            if (node->as.enum_decl.name) {
                Type *t = type_new(TYPE_ENUM);
                t->name = node->as.enum_decl.name;
                symtab_insert(c, &c->symbols, node->as.enum_decl.name, SYM_ENUM, t, node);

                for (int i = 0; i < node->as.enum_decl.variant_count; i++) {
                    node->type = callee_t->return_type;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_ASSIGN: {
            Type *tt = analyze_expr(c, node->as.assign.target);
            Type *vt = analyze_expr(c, node->as.assign.value);
            if (!type_equal(tt, vt) && tt->kind != TYPE_ERROR && vt->kind != TYPE_ERROR) {
                diag_error(c, node, "r3", "type mismatch in assignment");
            }
            node->type = tt;
            return tt;
        }

        case AST_INDEX: {
            Type *ot = analyze_expr(c, node->as.access.object);
            if (node->as.access.index)
                analyze_expr(c, node->as.access.index);
            if (ot && ot->kind == TYPE_PTR && ot->base)
                node->type = ot->base;
            else if (ot && ot->kind == TYPE_ARRAY && ot->base)
                node->type = ot->base;
            else
                node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_MEMBER: {
            Type *obj_t = analyze_expr(c, node->as.access.object);
            node->as.access.field_offset = -1;
            node->as.access.field_index = -1;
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
            }
            node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_DEREF:
            analyze_expr(c, node->as.access.object);
            node->type = type_new(TYPE_INT);
            return node->type;

        case AST_OR_HANDLER: {
            Type *lt = analyze_expr(c, node->as.binary.left);
            if (node->as.binary.right)
                analyze_stmt(c, node->as.binary.right);
            node->type = lt ? lt : type_new(TYPE_INT);
            return node->type;
        }

        case AST_AWAIT:
            if (node->as.ret_expr)
                node->type = analyze_expr(c, node->as.ret_expr);
            else
                node->type = type_new(TYPE_INT);
            return node->type;

        default:
            node->type = type_new(TYPE_ERROR);
            return node->type;
    }
}

static void analyze_stmt(Compiler *c, AstNode *node) {
    if (!node) return;
    switch (node->kind) {
        case AST_VAR_DECL:
        case AST_CONST_DECL: {
            Type *ty = node->as.var_decl.decl_type;
            //hi
            if (ty && ty->kind == TYPE_STRUCT && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type && st->type->kind == TYPE_STRUCT)
                    ty = st->type;
            } else if (ty && ty->kind == TYPE_ENUM && ty->name) {
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->type) ty = st->type;
            } else if (ty && ty->name) {
                // typedef alias
                Symbol *st = symtab_lookup(&c->symbols, ty->name);
                if (st && st->kind == SYM_TYPEDEF && st->type)
                    ty = st->type;
            }
            node->as.var_decl.decl_type = ty;

            if (ty && ty->kind == TYPE_AUTO && node->as.var_decl.init) {
                ty = analyze_expr(c, node->as.var_decl.init);
                node->as.var_decl.decl_type = ty;
            } else if (node->as.var_decl.init) {
                Type *it = analyze_expr(c, node->as.var_decl.init);
                if (ty && it && ty->kind != TYPE_AUTO && ty->kind != TYPE_ERROR &&
                    it->kind != TYPE_ERROR && !type_equal(ty, it)) {
                    if (ty->kind != TYPE_PTR && it->kind != TYPE_PTR &&
                        ty->kind != TYPE_STRUCT && it->kind != TYPE_STRUCT) {
                        diag_error(c, node, "r3", "initializer type mismatch");
                    }
                }
            }
            if (!ty) ty = type_new(TYPE_INT);
            symtab_insert(c, &c->symbols, node->as.var_decl.name,
                          node->as.var_decl.is_const ? SYM_CONST : SYM_VAR,
                          ty, node);
            break;
        }

        case AST_FUNC_DECL: {
            Type *ft = type_new(TYPE_FUNC);
            ft->return_type = node->as.func.return_type ?
                              node->as.func.return_type : type_new(TYPE_VOID);
            ft->param_count = node->as.func.param_count;
            ft->param_types = node->as.func.param_types;
            symtab_insert(c, &c->symbols, node->as.func.name, SYM_FUNC, ft, node);

            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.func.param_count; i++) {
                symtab_insert(c, &c->symbols,
                              node->as.func.param_names[i],
                              SYM_VAR,
                              node->as.func.param_types[i],
                              node);
            }
            int saved_tier = c->current_tier;
            c->current_tier = node->as.func.tier;
            c->current_func_return = ft->return_type;
            analyze_stmt(c, node->as.func.body);
            c->current_func_return = NULL;
            c->current_tier = saved_tier;
            symtab_pop(&c->symbols);
            break;
        }

        case AST_BLOCK:
            symtab_push(&c->symbols);
            for (int i = 0; i < node->as.block.stmt_count; i++)
                analyze_stmt(c, node->as.block.stmts[i]);
            for (int bi = 0; bi < SYMBOL_TABLE_SIZE; bi++) {
                for (Symbol *s = c->symbols.buckets[bi]; s; s = s->next) {
                    if (s->scope_depth != c->symbols.depth) continue;
                    if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
                    if (s->is_used || !s->name || s->name[0] == '_') continue;
                    fprintf(stderr, "%s:%d:%d: warning (r7): unused variable '%s'\n",
                            c->filename ? c->filename : "<source>",
                            s->node ? s->node->line : 0,
                            s->node ? s->node->col : 0,
                            s->name);
                }
            }
            symtab_pop(&c->symbols);
            break;

        case AST_IF:
            analyze_expr(c, node->as.if_stmt.cond);
            analyze_stmt(c, node->as.if_stmt.then_body);
            analyze_stmt(c, node->as.if_stmt.else_body);
            break;

        case AST_WHILE:
            analyze_expr(c, node->as.while_stmt.cond);
            analyze_stmt(c, node->as.while_stmt.body);
            break;

        case AST_FOR:
            analyze_stmt(c, node->as.for_stmt.init);
            if (node->as.for_stmt.cond) analyze_expr(c, node->as.for_stmt.cond);
            if (node->as.for_stmt.step) analyze_expr(c, node->as.for_stmt.step);
            analyze_stmt(c, node->as.for_stmt.body);
            break;

        case AST_FOR_IN:
            analyze_expr(c, node->as.for_in.iterable);
            if (node->as.for_in.var_name) {
                Type *ty = node->as.for_in.var_type ? node->as.for_in.var_type : type_new(TYPE_INT);
                symtab_insert(c, &c->symbols, node->as.for_in.var_name, SYM_VAR, ty, node);
            }
            analyze_stmt(c, node->as.for_in.body);
            break;

        case AST_SWITCH:
            if (node->as.switch_stmt.cond)
                analyze_expr(c, node->as.switch_stmt.cond);
            for (int i = 0; i < node->as.switch_stmt.case_count; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                if (!cs) continue;
                if (cs->as.case_stmt.value)
                    analyze_expr(c, cs->as.case_stmt.value);
                if (cs->as.case_stmt.body)
                    analyze_stmt(c, cs->as.case_stmt.body);
            }
            if (node->as.switch_stmt.default_body)
                analyze_stmt(c, node->as.switch_stmt.default_body);
            break;

        case AST_STRUCT_DECL:
            if (node->as.struct_decl.name) {
                Type *t = type_new(TYPE_STRUCT);
                t->name = node->as.struct_decl.name;
                t->field_count = node->as.struct_decl.field_count;
                if (t->field_count > 0) {
                    t->fields = xmalloc(sizeof(StructField) * (size_t)t->field_count);
                    int offset = 0;
                    for (int i = 0; i < t->field_count; i++) {
                        StructField *src = &node->as.struct_decl.fields[i];
                        t->fields[i].name = src->name;
                        t->fields[i].type = src->type ? src->type : type_new(TYPE_INT);
                        t->fields[i].offset = offset;
                        offset += 8;
                        src->offset = t->fields[i].offset;
                    }
                }
                symtab_insert(c, &c->symbols, node->as.struct_decl.name, SYM_STRUCT, t, node);
            }
            break;

        case AST_ENUM_DECL:
            if (node->as.enum_decl.name) {
                Type *t = type_new(TYPE_ENUM);
                t->name = node->as.enum_decl.name;
                symtab_insert(c, &c->symbols, node->as.enum_decl.name, SYM_ENUM, t, node);
                for (int i = 0; i < node->as.enum_decl.variant_count; i++) {
                    EnumVariant *v = &node->as.enum_decl.variants[i];
                    if (v && v->name) {
                        Type *vt = type_new(TYPE_INT);
                        AstNode *lit = xmalloc(sizeof(AstNode));
                        memset(lit, 0, sizeof(AstNode));
                        lit->kind = AST_INT_LIT;
                        lit->as.int_val = v->value;
                        lit->type = vt;
                        symtab_insert(c, &c->symbols, v->name, SYM_CONST, vt, lit);
                    }
                }
            }
            break;

        case AST_RETURN:
            if (node->as.ret_expr)
                analyze_expr(c, node->as.ret_expr);
            break;

        case AST_EXPR_STMT:
            analyze_expr(c, node->as.binary.left);
            break;

        case AST_ASSIGN:
            analyze_expr(c, node);
            break;

        case AST_DEFER:
            analyze_stmt(c, node->as.defer_stmt);
            break;

        case AST_UNSAFE_BLOCK:
            c->unsafe_depth++;
            analyze_stmt(c, node->as.defer_stmt);
            c->unsafe_depth--;
            break;

        case AST_CAPABILITY_USE:
            if (node->as.name) {
                unsigned h = 5381;
                for (const char *p = node->as.name; *p; p++)
                    h = ((h << 5) + h) + (unsigned char)*p;
                c->capabilities |= (1u << (h & 31));
            }
            break;

        case AST_YIELD:
        case AST_SPAWN:
        case AST_AWAIT:
            if (node->as.ret_expr)
                analyze_expr(c, node->as.ret_expr);
            break;

        case AST_IMPORT:
        case AST_EXPORT:
        case AST_MACRO_OVERRIDE:
            break;

        case AST_TYPEDEF:
            //I’m tired of writing this shit
            if (node->as.name && node->type) {
                symtab_insert(c, &c->symbols, node->as.name, SYM_TYPEDEF, node->type, node);
            }
            break;

        case AST_THROW:
            if (node->as.ret_expr)
                analyze_expr(c, node->as.ret_expr);
            break;

        default:
            break;
    }
}

bool semantic_analyze(Compiler *c, AstNode *program) {
    symtab_init(&c->symbols);
    c->unsafe_depth = 0;
    c->current_tier = 0;
    c->capabilities = 0;
    Type *t_void = type_new(TYPE_VOID);
    Type *t_int  = type_new(TYPE_INT);
    Type *t_str  = type_new(TYPE_STRING);

    Type *fn_print = type_new(TYPE_FUNC);
    fn_print->return_type = t_void;
    symtab_insert(c, &c->symbols, "print",      SYM_FUNC, fn_print, NULL);
    symtab_insert(c, &c->symbols, "print_int",  SYM_FUNC, fn_print, NULL);
    symtab_insert(c, &c->symbols, "print_str",  SYM_FUNC, fn_print, NULL);
    symtab_insert(c, &c->symbols, "print_char", SYM_FUNC, fn_print, NULL);
    symtab_insert(c, &c->symbols, "printf",     SYM_FUNC, fn_print, NULL);
    Type *fn_int = type_new(TYPE_FUNC);
    fn_int->return_type = t_int;
    symtab_insert(c, &c->symbols, "rand",   SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "system", SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "strlen", SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "strcmp", SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "abs",    SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "min",    SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "max",    SYM_FUNC, fn_int, NULL);
    {
        Type *fn_void = type_new(TYPE_FUNC);
        fn_void->return_type = type_new(TYPE_VOID);
        symtab_insert(c, &c->symbols, "strcpy", SYM_FUNC, fn_void, NULL);
        symtab_insert(c, &c->symbols, "strcat", SYM_FUNC, fn_void, NULL);
        Type *fn_p = type_new(TYPE_FUNC);
        fn_p->return_type = type_new(TYPE_PTR);
        symtab_insert(c, &c->symbols, "strbuf", SYM_FUNC, fn_p, NULL);
    }

    Type *fn_str = type_new(TYPE_FUNC);
    fn_str->return_type = t_str;
    symtab_insert(c, &c->symbols, "input", SYM_FUNC, fn_str, NULL);
    symtab_insert(c, &c->symbols, "input_int", SYM_FUNC, fn_int, NULL);

    Type *fn_end = type_new(TYPE_FUNC);
    fn_end->return_type = t_void;
    symtab_insert(c, &c->symbols, "end",   SYM_FUNC, fn_end, NULL);
    symtab_insert(c, &c->symbols, "error", SYM_FUNC, fn_end, NULL);
    Type *fn_ptr = type_new(TYPE_FUNC);
    fn_ptr->return_type = type_new(TYPE_PTR);
    symtab_insert(c, &c->symbols, "raw_alloc",   SYM_FUNC, fn_ptr, NULL);
    symtab_insert(c, &c->symbols, "raw_free",    SYM_FUNC, fn_end, NULL);
    symtab_insert(c, &c->symbols, "raw_realloc", SYM_FUNC, fn_ptr, NULL);
    symtab_insert(c, &c->symbols, "add",         SYM_FUNC, fn_ptr, NULL);
    Type *fn_dict = type_new(TYPE_FUNC);
    fn_dict->return_type = type_new(TYPE_PTR);
    Type *fn_dict_void = type_new(TYPE_FUNC);
    fn_dict_void->return_type = t_void;
    Type *fn_dict_int = type_new(TYPE_FUNC);
    fn_dict_int->return_type = t_int;
    symtab_insert(c, &c->symbols, "dict_new", SYM_FUNC, fn_dict, NULL);
    symtab_insert(c, &c->symbols, "dict_set", SYM_FUNC, fn_dict_void, NULL);
    symtab_insert(c, &c->symbols, "dict_get", SYM_FUNC, fn_dict_int, NULL);
    symtab_insert(c, &c->symbols, "dict_free", SYM_FUNC, fn_dict_void, NULL);
    symtab_insert(c, &c->symbols, "dict_size", SYM_FUNC, fn_dict_int, NULL);
    symtab_insert(c, &c->symbols, "dict_has", SYM_FUNC, fn_dict_int, NULL);
    symtab_insert(c, &c->symbols, "dict_key_at", SYM_FUNC, fn_dict, NULL);
    symtab_insert(c, &c->symbols, "dict_val_at", SYM_FUNC, fn_dict_int, NULL);
    symtab_insert(c, &c->symbols, "rmx_dict_new", SYM_FUNC, fn_dict, NULL);
    symtab_insert(c, &c->symbols, "rmx_dict_size", SYM_FUNC, fn_dict_int, NULL);
    symtab_insert(c, &c->symbols, "rmx_dict_key_at", SYM_FUNC, fn_dict, NULL);
    symtab_insert(c, &c->symbols, "rmx_dict_val_at", SYM_FUNC, fn_dict_int, NULL);
    analyze_stmt(c, program);
    for (int b = 0; b < SYMBOL_TABLE_SIZE; b++) {
        for (Symbol *s = c->symbols.buckets[b]; s; s = s->next) {
            if (!s->name) continue;
            if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
            if (s->is_used) continue;
            if (s->name[0] == '_') continue;
            int line = s->node ? s->node->line : 0;
            int col  = s->node ? s->node->col  : 0;
            fprintf(stderr, "%s:%d:%d: warning (r7): unused variable '%s'\n",
                    c->filename ? c->filename : "<source>", line, col, s->name);
        }
    }

    return c->error_count == 0;
}
