//semantic.c
//role: types, symbols, and name resolution.
//builds the symbol table, checks call arity/types, GC function policy,
//and rejects moral-error identifiers such as NULL.
#include "compiler.h"

Type *type_new(TypeKind kind) {
    Type *t = xmalloc(sizeof(Type));
    memset(t, 0, sizeof(Type));
    t->kind = kind;
    return t;
}

static int g_in_gc_func = 0;
static const char *g_current_func_name = NULL;
static int is_voidptr_type(Type *t) {
    return t && t->kind == TYPE_PTR && t->base && t->base->kind == TYPE_VOID;
}

static int is_func_ptr_type(Type *t) {
    return t && t->kind == TYPE_PTR && t->base && t->base->kind == TYPE_FUNC;
}

bool type_equal(Type *a, Type *b) {
    if (!a || !b) return false;

    if ((a->kind == TYPE_ENUM && b->kind == TYPE_INT) ||
        (a->kind == TYPE_INT && b->kind == TYPE_ENUM))
        return true;

        //any / voidptr are compatible with each other
    if (is_voidptr_type(a) && is_voidptr_type(b))
        return true;

    if (a->kind != b->kind) return false;
    switch (a->kind) {
        case TYPE_PTR:
            if (is_voidptr_type(a) || is_voidptr_type(b))
                return true;
            if (!a->base || !b->base) return a->base == b->base;
            return type_equal(a->base, b->base);
        case TYPE_ARRAY:
            return type_equal(a->base, b->base) && a->array_size == b->array_size;
        case TYPE_DICT:
            return type_equal(a->key_type, b->key_type) &&
                   type_equal(a->val_type, b->val_type);
        case TYPE_FUNC: {
            if (!type_equal(a->return_type ? a->return_type : type_new(TYPE_VOID),
                            b->return_type ? b->return_type : type_new(TYPE_VOID)))
                return false;
            if (a->param_count != b->param_count) return false;
            for (int i = 0; i < a->param_count; i++) {
                if (!type_equal(a->param_types[i], b->param_types[i]))
                    return false;
            }
            return true;
        }
        case TYPE_STRUCT:
        case TYPE_ENUM:
            if (a->name && b->name) return strcmp(a->name, b->name) == 0;
                        //unnamed: equal only if same pointer identity
            return a == b;
        default:
            return true;
    }
}

//assignment compatibility: func decays to matching func ptr; any/voidptr <-> any ptr
static int type_assignable(Type *dst, Type *src) {
    if (!dst || !src) return 0;
    if (type_equal(dst, src)) return 1;
        //char <-> int <-> bool
    {
        int di = dst->kind == TYPE_INT || dst->kind == TYPE_CHAR || dst->kind == TYPE_BOOL;
        int si = src->kind == TYPE_INT || src->kind == TYPE_CHAR || src->kind == TYPE_BOOL;
        if (di && si) return 1;
    }
        //string <-> ptr (C-string style)
    if ((dst->kind == TYPE_STRING && src->kind == TYPE_PTR) ||
        (dst->kind == TYPE_PTR && src->kind == TYPE_STRING))
        return 1;
        //zero keyword becomes int; only allow int->ptr here for null-like 0,
    //not int->string (that caused var string s = 5)
    if (src->kind == TYPE_INT && dst->kind == TYPE_PTR)
        return 1;
        //anonymous struct literal -> named struct
    if (dst->kind == TYPE_STRUCT && src->kind == TYPE_STRUCT) {
        if (dst->name && !src->name) return 1;
        if (src->name && dst->name && strcmp(src->name, dst->name) == 0) return 1;
    }
        //function value -> function pointer of same signature
    if (is_func_ptr_type(dst) && src->kind == TYPE_FUNC)
        return type_equal(dst->base, src);
    if (is_func_ptr_type(src) && dst->kind == TYPE_FUNC)
        return type_equal(src->base, dst);
        //any / voidptr accepts any pointer; any pointer accepts voidptr with care
    if (is_voidptr_type(dst) && src->kind == TYPE_PTR) return 1;
    if (is_voidptr_type(src) && dst->kind == TYPE_PTR) return 1;
    //ptr[array T [N]] <-> ptr[T] (array pointer decays for assignment either way)

    if (dst->kind == TYPE_PTR && src->kind == TYPE_PTR && dst->base && src->base) {
        if (dst->base->kind == TYPE_ARRAY && dst->base->base &&
            type_equal(dst->base->base, src->base))
            return 1;
        if (src->base->kind == TYPE_ARRAY && src->base->base &&
            type_equal(src->base->base, dst->base))
            return 1;
    }
        //null/voidptr can initialize int (as 0)
    if (is_voidptr_type(src) && (dst->kind == TYPE_INT || dst->kind == TYPE_BOOL || dst->kind == TYPE_CHAR))
        return 1;
        //float/int handled elsewhere
    return 0;
}

const char *type_name(Type *t) {
    static char bufs[4][512];
    static int bi = 0;
    char *buf = bufs[bi++ & 3];
    if (!t) return "<null>";
    switch (t->kind) {
        case TYPE_VOID:   return "void";
        case TYPE_INT:    return "int";
        case TYPE_DOUBLE: return "double";
        case TYPE_FLOAT:  return "float";
        case TYPE_CHAR:   return "char";
        case TYPE_BOOL:   return "bool";
        case TYPE_STRING: return "string";
        case TYPE_PTR: {
            if (t->name && (strcmp(t->name, "any") == 0 || strcmp(t->name, "voidptr") == 0))
                return t->name;
            if (t->base && t->base->kind == TYPE_FUNC) {
                                //ptr[func(...)->T]
                Type *f = t->base;
                char inner[400];
                int n = 0;
                n += snprintf(inner + n, sizeof(inner) - (size_t)n, "func(");
                for (int i = 0; i < f->param_count; i++) {
                    if (i) n += snprintf(inner + n, sizeof(inner) - (size_t)n, ", ");
                    n += snprintf(inner + n, sizeof(inner) - (size_t)n, "%s",
                                  type_name(f->param_types[i]));
                }
                n += snprintf(inner + n, sizeof(inner) - (size_t)n, ")");
                if (f->return_type && f->return_type->kind != TYPE_VOID)
                    n += snprintf(inner + n, sizeof(inner) - (size_t)n, " -> %s",
                                  type_name(f->return_type));
                snprintf(buf, 512, "ptr[%s]", inner);
                return buf;
            }
            if (t->base) {
                snprintf(buf, 512, "ptr[%s]", type_name(t->base));
                return buf;
            }
            return "ptr";
        }
        case TYPE_ARRAY: {
            if (t->array_size > 0)
                snprintf(buf, 512, "array %s [%d]",
                         t->base ? type_name(t->base) : "?", t->array_size);
            else
                snprintf(buf, 512, "array %s",
                         t->base ? type_name(t->base) : "?");
            return buf;
        }
        case TYPE_STRUCT: return t->name ? t->name : "struct";
        case TYPE_ENUM:   return t->name ? t->name : "enum";
        case TYPE_DICT:   return "dict";
        case TYPE_FUNC: {
            int n = 0;
            n += snprintf(buf + n, sizeof(buf) - (size_t)n, "func(");
            for (int i = 0; i < t->param_count; i++) {
                if (i) n += snprintf(buf + n, sizeof(buf) - (size_t)n, ", ");
                n += snprintf(buf + n, sizeof(buf) - (size_t)n, "%s",
                              type_name(t->param_types[i]));
            }
            n += snprintf(buf + n, sizeof(buf) - (size_t)n, ")");
            if (t->return_type && t->return_type->kind != TYPE_VOID)
                snprintf(buf + n, sizeof(buf) - (size_t)n, " -> %s",
                         type_name(t->return_type));
            return buf;
        }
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
            //allow .rmh prototype then real definition (or reverse order)
            if (kind == SYM_FUNC && s->kind == SYM_FUNC && s->node && node &&
                s->node->kind == AST_FUNC_DECL && node->kind == AST_FUNC_DECL) {
                int old_body = s->node->as.func.body != NULL;
                int new_body = node->as.func.body != NULL;
                if (old_body != new_body) {
                    if (new_body) {
                        s->node = node;
                        s->type = type;
                    }
                    return s;
                }
            }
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

static char **fn_names;
static int fn_names_n, fn_names_cap, loop_depth, switch_depth;

//returns a fresh name if `name` was already declared in the current function
static char *unique_local(const char *name) {
    int seen = 0;
    for (int i = 0; i < fn_names_n; i++)
        if (strcmp(fn_names[i], name) == 0) { seen = 1; break; }
    if (fn_names_n == fn_names_cap) {
        fn_names_cap = fn_names_cap ? fn_names_cap * 2 : 64;
        fn_names = xrealloc(fn_names, sizeof(char *) * (size_t)fn_names_cap);
    }
    fn_names[fn_names_n++] = strndup_own(name, strlen(name));
    if (!seen) return NULL;
    char buf[256];
    snprintf(buf, sizeof buf, "%s$%d", name, fn_names_n);
    return strndup_own(buf, strlen(buf));
}

//a bare type name is parsed as a struct: fill in fields (or turn it into an enum)
static void resolve_type(Compiler *c, Type *t) {
    while (t && (t->kind == TYPE_PTR || t->kind == TYPE_ARRAY)) t = t->base;
    if (!t || t->kind != TYPE_STRUCT || !t->name || t->fields) return;
    Symbol *st = symtab_lookup(&c->symbols, t->name);
    if (!st || !st->type) return;
    if (st->type->kind == TYPE_ENUM) t->kind = TYPE_ENUM;
    else if (st->type->kind == TYPE_STRUCT) {
        t->fields = st->type->fields;
        t->field_count = st->type->field_count;
    }
}

static int is_scalar_num(const Type *t) {
    return t && (t->kind == TYPE_INT || t->kind == TYPE_CHAR || t->kind == TYPE_BOOL ||
                 t->kind == TYPE_ENUM || t->kind == TYPE_FLOAT || t->kind == TYPE_DOUBLE);
}

static int body_has_return(AstNode *n) {
    if (!n) return 0;
    if (n->kind == AST_RETURN) return 1;
    if (n->kind == AST_BLOCK) {
        for (int i = 0; i < n->as.block.stmt_count; i++)
            if (body_has_return(n->as.block.stmts[i])) return 1;
        return 0;
    }
    if (n->kind == AST_IF) {
        //need both branches to return

        if (n->as.if_stmt.else_body)
            return body_has_return(n->as.if_stmt.then_body) &&
                   body_has_return(n->as.if_stmt.else_body);
        return 0;
    }
    if (n->kind == AST_WHILE)
        return body_has_return(n->as.while_stmt.body);
    if (n->kind == AST_FOR)
        return body_has_return(n->as.for_stmt.body);
    if (n->kind == AST_FOR_IN)
        return body_has_return(n->as.for_in.body);
    if (n->kind == AST_SWITCH) {
        if (n->as.switch_stmt.cases) {
            for (int i = 0; i < n->as.switch_stmt.case_count; i++)
                if (body_has_return(n->as.switch_stmt.cases[i])) return 1;
        }
        if (n->as.switch_stmt.default_body && body_has_return(n->as.switch_stmt.default_body))
            return 1;
    }
    return 0;
}

static void  analyze_stmt(Compiler *c, AstNode *node);

static Type *analyze_expr(Compiler *c, AstNode *node) {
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

            if (callee_t && callee_t->kind == TYPE_FUNC && callee_t->return_type)
                node->type = callee_t->return_type;
            else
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
            if (node->as.access.index)
                analyze_expr(c, node->as.access.index);
            if (ot && ot->kind == TYPE_PTR && ot->base) {
                //ptr[array T [N]][i] -> T;  ptr[T][i] -> T

                if (ot->base->kind == TYPE_ARRAY && ot->base->base)
                    node->type = ot->base->base;
                else
                    node->type = ot->base;
            } else if (ot && ot->kind == TYPE_ARRAY && ot->base)
                node->type = ot->base;
            else
                node->type = type_new(TYPE_INT);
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
            }

            node->type = type_new(TYPE_INT);
            return node->type;
        }

        case AST_DEREF: {
            Type *ot = analyze_expr(c, node->as.access.object);
            if (ot && ot->kind == TYPE_PTR && ot->base)
                node->type = ot->base;
            else
                node->type = type_new(TYPE_INT);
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

        default:
            node->type = type_new(TYPE_ERROR);
            return node->type;
    }
}

//a bare identifier in type position is parsed as a struct name, so make sure it exists.
static const AstNode *top_level;

static int declared_at_top(const char *name) {
    for (int i = 0; top_level && i < top_level->as.block.stmt_count; i++) {
        const AstNode *d = top_level->as.block.stmts[i];
        if (!d) continue;
        const char *n = d->kind == AST_STRUCT_DECL ? d->as.struct_decl.name
                      : d->kind == AST_ENUM_DECL ? d->as.enum_decl.name : NULL;
        if (n && strcmp(n, name) == 0) return 1;
    }
    return 0;
}

static void check_type_name(Compiler *c, AstNode *node, const Type *t) {
    while (t && (t->kind == TYPE_PTR || t->kind == TYPE_ARRAY)) t = t->base;
    if (!t || t->kind != TYPE_STRUCT || !t->name) return;
    Symbol *st = symtab_lookup(&c->symbols, t->name);
    if (st && st->type && (st->type->kind == TYPE_STRUCT || st->type->kind == TYPE_ENUM ||
                           st->kind == SYM_TYPEDEF))
        return;
    if (declared_at_top(t->name)) return;
    diag_error(c, node, "r2", "unknown type '%s'", t->name);
}

static void analyze_stmt(Compiler *c, AstNode *node) {
    if (!node) return;

    switch (node->kind) {
        case AST_VAR_DECL:
        case AST_CONST_DECL: {
            Type *ty = node->as.var_decl.decl_type;
            check_type_name(c, node, ty);

            //array must have a positive fixed size
            if (ty && ty->kind == TYPE_ARRAY) {
                if (ty->array_size < 0) {
                    diag_error(c, node, "r2",
                        "array type needs a fixed size, e.g. array int [4]");
                } else if (ty->array_size == 0) {
                    diag_error(c, node, "r2",
                        "array size must be greater than 0");
                }
            }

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
            resolve_type(c, ty);

            if (ty && ty->kind == TYPE_AUTO && node->as.var_decl.init) {
                ty = analyze_expr(c, node->as.var_decl.init);
                node->as.var_decl.decl_type = ty;
            } else if (node->as.var_decl.init) {
                Type *it = analyze_expr(c, node->as.var_decl.init);
                if (ty && it && ty->kind != TYPE_AUTO && ty->kind != TYPE_ERROR &&
                    it->kind != TYPE_ERROR && !type_equal(ty, it)) {
                    int tf = (ty->kind == TYPE_FLOAT || ty->kind == TYPE_DOUBLE);
                    int iff = (it->kind == TYPE_FLOAT || it->kind == TYPE_DOUBLE);
                    int ti = (ty->kind == TYPE_INT || ty->kind == TYPE_CHAR || ty->kind == TYPE_BOOL);
                    int ii = (it->kind == TYPE_INT || it->kind == TYPE_CHAR || it->kind == TYPE_BOOL);
                    int numeric_ok = (tf && ii) || (ti && iff) || (tf && iff);
                    if (!numeric_ok && !type_assignable(ty, it) &&
                        ty->kind != TYPE_STRUCT && it->kind != TYPE_STRUCT) {
                        diag_error(c, node, "r3",
                            "initializer type mismatch: expected '%s', got '%s'",
                            type_name(ty), type_name(it));
                    }
                }
                //narrowing: char / bool from int literal
                if (ty && node->as.var_decl.init->kind == AST_INT_LIT) {
                    int64_t v = node->as.var_decl.init->as.int_val;
                    if (ty->kind == TYPE_CHAR && (v < -128 || v > 255)) {
                        diag_error(c, node, "r3",
                            "char initializer %lld out of range (-128..255)",
                            (long long)v);
                    }
                    if (ty->kind == TYPE_BOOL && v != 0 && v != 1) {
                        diag_error(c, node, "r3",
                            "bool initializer must be 0 or 1, got %lld",
                            (long long)v);
                    }
                }
                                //array length vs initializer element count
                if (ty && ty->kind == TYPE_ARRAY && ty->array_size > 0 &&
                    node->as.var_decl.init &&
                    node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                    int got = node->as.var_decl.init->as.block.stmt_count;
                    if (got != ty->array_size) {
                        diag_error(c, node, "r3",
                            "array initializer has %d element(s), expected %d",
                            got, ty->array_size);
                    }
                }
            }
            if (!ty) ty = type_new(TYPE_INT);
            Symbol *ns = symtab_insert(c, &c->symbols, node->as.var_decl.name,
                          node->as.var_decl.is_const ? SYM_CONST : SYM_VAR,
                          ty, node);
            char *uq = unique_local(node->as.var_decl.name);
            if (uq && ns) {
                ns->ir_name = uq;
                node->as.var_decl.name = uq;
            }
            break;
        }

        case AST_FUNC_DECL: {
            Type *ft = type_new(TYPE_FUNC);
            ft->return_type = node->as.func.return_type ?
                              node->as.func.return_type : type_new(TYPE_VOID);
            ft->param_count = node->as.func.param_count;
            ft->param_types = node->as.func.param_types;
                        //may already be registered in pass 1
            Symbol *existing = node->as.func.name
                ? symtab_lookup(&c->symbols, node->as.func.name) : NULL;
            if (!existing || existing->kind != SYM_FUNC) {
                symtab_insert(c, &c->symbols, node->as.func.name, SYM_FUNC, ft, node);
            } else if (existing->node && existing->node->kind == AST_FUNC_DECL &&
                       !existing->node->as.func.body && node->as.func.body) {
                //prototype from .rmh, now the real definition
                existing->node = node;
                existing->type = ft;
            } else if (existing->node && existing->node->kind == AST_FUNC_DECL &&
                       existing->node->as.func.body && !node->as.func.body) {
                //definition already seen; keep prototype as no-op
                ft = existing->type ? existing->type : ft;
            } else if (existing->node && existing->node != node &&
                       existing->node->as.func.body && node->as.func.body) {
                diag_error(c, node, "r3", "redefinition of '%s'",
                           node->as.func.name ? node->as.func.name : "?");
            } else {
                ft = existing->type ? existing->type : ft;
            }

            symtab_push(&c->symbols);
            fn_names_n = 0;
            loop_depth = switch_depth = 0;
            resolve_type(c, ft->return_type);
            check_type_name(c, node, ft->return_type);
            for (int i = 0; i < node->as.func.param_count; i++) {
                resolve_type(c, node->as.func.param_types[i]);
                check_type_name(c, node, node->as.func.param_types[i]);
                (void)unique_local(node->as.func.param_names[i]);
                symtab_insert(c, &c->symbols,
                              node->as.func.param_names[i],
                              SYM_VAR,
                              node->as.func.param_types[i],
                              node);
            }
            int saved_tier = c->current_tier;
            int saved_gc = g_in_gc_func;
            const char *saved_fn = g_current_func_name;
            c->current_tier = node->as.func.tier;
            g_in_gc_func = node->as.func.is_gc ? 1 : 0;
            g_current_func_name = node->as.func.name;
            c->current_func_return = ft->return_type;
            //body may be null for .rmh prototypes
            if (node->as.func.body) {
                analyze_stmt(c, node->as.func.body);
                if (ft->return_type && ft->return_type->kind != TYPE_VOID &&
                    !body_has_return(node->as.func.body)) {
                    diag_error(c, node, "r3",
                        "non-void function '%s' may not return a value",
                        node->as.func.name ? node->as.func.name : "?");
                }
            }
            c->current_func_return = NULL;
            c->current_tier = saved_tier;
            g_in_gc_func = saved_gc;
            g_current_func_name = saved_fn;
            symtab_pop(&c->symbols);
            break;
        }

        case AST_BLOCK:
            symtab_push(&c->symbols);
            //pass 1: register function signatures for mutual recursion
            //(skip duplicates here - AST_FUNC_DECL reports redefinition once)
            for (int i = 0; i < node->as.block.stmt_count; i++) {
                AstNode *s = node->as.block.stmts[i];
                if (!s || s->kind != AST_FUNC_DECL || !s->as.func.name) continue;
                Symbol *ex = symtab_lookup(&c->symbols, s->as.func.name);
                if (ex && ex->kind == SYM_FUNC && ex->scope_depth == c->symbols.depth)
                    continue;
                Type *ft = type_new(TYPE_FUNC);
                ft->return_type = s->as.func.return_type ?
                                  s->as.func.return_type : type_new(TYPE_VOID);
                ft->param_count = s->as.func.param_count;
                ft->param_types = s->as.func.param_types;
                symtab_insert(c, &c->symbols, s->as.func.name, SYM_FUNC, ft, s);
            }
            for (int i = 0; i < node->as.block.stmt_count; i++)
                analyze_stmt(c, node->as.block.stmts[i]);

            for (int bi = 0; bi < SYMBOL_TABLE_SIZE; bi++) {
                for (Symbol *s = c->symbols.buckets[bi]; s; s = s->next) {
                    if (s->scope_depth != c->symbols.depth) continue;
                    if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
                    if (s->is_used || !s->name || s->name[0] == '_') continue;
                    if (s->node && s->node->line == 0) continue;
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
            loop_depth++;
            analyze_stmt(c, node->as.while_stmt.body);
            loop_depth--;
            break;

        case AST_FOR:
            symtab_push(&c->symbols);
            analyze_stmt(c, node->as.for_stmt.init);
            if (node->as.for_stmt.cond) analyze_expr(c, node->as.for_stmt.cond);
            if (node->as.for_stmt.step) analyze_expr(c, node->as.for_stmt.step);
            loop_depth++;
            analyze_stmt(c, node->as.for_stmt.body);
            loop_depth--;
            symtab_pop(&c->symbols);
            break;

        case AST_FOR_IN: {
            symtab_push(&c->symbols);
            Type *it = analyze_expr(c, node->as.for_in.iterable);
            Type *elem = type_new(TYPE_INT);
            if (it && it->kind == TYPE_ARRAY && it->base)
                elem = it->base;
            else if (it && it->kind == TYPE_INT) {
                elem = type_new(TYPE_INT);
            } else if (it && it->kind != TYPE_ERROR && it->kind != TYPE_INT) {
                diag_error(c, node, "r3",
                    "for-in expects array or integer range, got '%s'",
                    type_name(it));
            }
            if (node->as.for_in.var_name) {
                Type *ty = node->as.for_in.var_type ? node->as.for_in.var_type : elem;
                node->as.for_in.var_type = ty;
                Symbol *ns = symtab_insert(c, &c->symbols, node->as.for_in.var_name, SYM_VAR, ty, node);
                char *uq = unique_local(node->as.for_in.var_name);
                if (uq && ns) {
                    ns->ir_name = uq;
                    node->as.for_in.var_name = uq;
                }
            }
            loop_depth++;
            analyze_stmt(c, node->as.for_in.body);
            loop_depth--;
            symtab_pop(&c->symbols);
            break;
        }

        case AST_BREAK:
            if (!loop_depth && !switch_depth)
                diag_error(c, node, "r3", "'break' outside of a loop or switch");
            break;

        case AST_CONTINUE:
            if (!loop_depth)
                diag_error(c, node, "r3", "'continue' outside of a loop");
            break;

        case AST_SWITCH:
            switch_depth++;
            if (node->as.switch_stmt.cond)
                analyze_expr(c, node->as.switch_stmt.cond);
            for (int i = 0; i < node->as.switch_stmt.case_count; i++) {
                AstNode *cs = node->as.switch_stmt.cases[i];
                if (!cs) continue;
                if (cs->as.case_stmt.value) {
                    analyze_expr(c, cs->as.case_stmt.value);
                    //duplicate case values (int literals only)
                    if (cs->as.case_stmt.value->kind == AST_INT_LIT) {
                        int64_t v = cs->as.case_stmt.value->as.int_val;
                        for (int j = 0; j < i; j++) {
                            AstNode *prev = node->as.switch_stmt.cases[j];
                            if (prev && prev->as.case_stmt.value &&
                                prev->as.case_stmt.value->kind == AST_INT_LIT &&
                                prev->as.case_stmt.value->as.int_val == v) {
                                diag_error(c, cs, "r3",
                                    "duplicate case value %lld in switch",
                                    (long long)v);
                                break;
                            }
                        }
                    }
                }
                if (cs->as.case_stmt.body)
                    analyze_stmt(c, cs->as.case_stmt.body);
            }
            if (node->as.switch_stmt.default_body)
                analyze_stmt(c, node->as.switch_stmt.default_body);
            switch_depth--;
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
                        if (src->name) {
                            for (int j = 0; j < i; j++) {
                                if (t->fields[j].name &&
                                    strcmp(t->fields[j].name, src->name) == 0) {
                                    diag_error(c, node, "r3",
                                        "duplicate field '%s' in struct '%s'",
                                        src->name, node->as.struct_decl.name);
                                    break;
                                }
                            }
                        }
                        t->fields[i].name = src->name;
                        t->fields[i].type = src->type ? src->type : type_new(TYPE_INT);
                        t->fields[i].offset = offset;
                        resolve_type(c, t->fields[i].type);
                        check_type_name(c, node, t->fields[i].type);
                        if (t->fields[i].type->kind == TYPE_ARRAY)
                            diag_error(c, node, "r3", "array fields in structs are not supported yet");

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
                        for (int j = 0; j < i; j++) {
                            EnumVariant *prev = &node->as.enum_decl.variants[j];
                            if (prev && prev->name && strcmp(prev->name, v->name) == 0) {
                                diag_error(c, node, "r3",
                                    "duplicate enum variant '%s'", v->name);
                                break;
                            }
                        }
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

        case AST_RETURN: {
            Type *got = NULL;
            if (node->as.ret_expr)
                got = analyze_expr(c, node->as.ret_expr);
            //warn on return &local
            if (node->as.ret_expr && node->as.ret_expr->kind == AST_UNARY &&
                node->as.ret_expr->as.binary.op == TOK_AMP) {
                AstNode *opnd = node->as.ret_expr->as.binary.right ?
                    node->as.ret_expr->as.binary.right : node->as.ret_expr->as.binary.left;
                if (opnd && opnd->kind == AST_IDENT && opnd->as.name) {
                    Symbol *s = symtab_lookup(&c->symbols, opnd->as.name);
                    if (s && (s->kind == SYM_VAR || s->kind == SYM_CONST) &&
                        s->node && s->node->kind != AST_FUNC_DECL) {
                        //heuristic: if symbol was inserted in current function scope it is local
                        fprintf(stderr, "%s:%d:%d: warning (r7): returning address of local variable '%s'\n",
                                c->filename ? c->filename : "<source>",
                                node->line, node->col, opnd->as.name);
                    }
                }
            }
            Type *expect = c->current_func_return;
            if (expect) {
                if (expect->kind == TYPE_VOID) {
                    if (node->as.ret_expr)
                        diag_error(c, node, "r3",
                            "void function must not return a value");
                } else if (!node->as.ret_expr) {
                    diag_error(c, node, "r3",
                        "non-void function must return a value of type '%s'",
                        type_name(expect));
                } else if (got) {
                    int ok = type_equal(expect, got) || type_assignable(expect, got);
                    int ef = expect->kind == TYPE_FLOAT || expect->kind == TYPE_DOUBLE;
                    int gf = got->kind == TYPE_FLOAT || got->kind == TYPE_DOUBLE;
                    int ei = expect->kind == TYPE_INT || expect->kind == TYPE_CHAR || expect->kind == TYPE_BOOL;
                    int gi = got->kind == TYPE_INT || got->kind == TYPE_CHAR || got->kind == TYPE_BOOL;
                    if (!ok && !((ef && gi) || (ei && gf) || (ef && gf)))
                        diag_error(c, node, "r3",
                            "return type mismatch: expected '%s', got '%s'",
                            type_name(expect), type_name(got));
                }
            }
            break;
        }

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
            if (g_current_func_name && strcmp(g_current_func_name, "main") == 0) {
                diag_error(c, node, "r3",
                    "yield is not allowed in main (use a separate generator function)");
            }
            if (node->as.ret_expr)
                analyze_expr(c, node->as.ret_expr);
            break;
        case AST_SPAWN:
            if (node->as.ret_expr)
                analyze_expr(c, node->as.ret_expr);
            break;
        case AST_AWAIT:
            if (node->as.ret_expr) {
                Type *t = analyze_expr(c, node->as.ret_expr);
                //await of a plain int literal is almost certainly a mistake
                if (node->as.ret_expr->kind == AST_INT_LIT) {
                    diag_error(c, node, "r3",
                        "await expects a spawn handle, not a literal");
                }
                (void)t;
            }
            break;

        case AST_IMPORT:
        case AST_EXPORT:
        case AST_MACRO_OVERRIDE:
            break;

        case AST_TYPEDEF:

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
    symtab_insert(c, &c->symbols, "print_float", SYM_FUNC, fn_print, NULL);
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
    symtab_insert(c, &c->symbols, "clamp",  SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "sign",   SYM_FUNC, fn_int, NULL);
    symtab_insert(c, &c->symbols, "len",    SYM_FUNC, fn_int, NULL);
    {
        Type *fn_void = type_new(TYPE_FUNC);
        fn_void->return_type = type_new(TYPE_VOID);
        symtab_insert(c, &c->symbols, "assert", SYM_FUNC, fn_void, NULL);
        symtab_insert(c, &c->symbols, "strcpy", SYM_FUNC, fn_void, NULL);
        symtab_insert(c, &c->symbols, "strcat", SYM_FUNC, fn_void, NULL);
        Type *fn_sb = type_new(TYPE_FUNC);
        fn_sb->return_type = type_new(TYPE_STRING);
        symtab_insert(c, &c->symbols, "strbuf", SYM_FUNC, fn_sb, NULL);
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
    symtab_insert(c, &c->symbols, "gc_alloc",    SYM_FUNC, fn_ptr, NULL);
    symtab_insert(c, &c->symbols, "gc_collect",  SYM_FUNC, fn_print, NULL);
    symtab_insert(c, &c->symbols, "gc_strdup",   SYM_FUNC, fn_ptr, NULL);
    symtab_insert(c, &c->symbols, "gc_used",     SYM_FUNC, fn_print, NULL);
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

    top_level = program;
    analyze_stmt(c, program);

    for (int i = 0; program && program->kind == AST_BLOCK && i < program->as.block.stmt_count; i++) {
        AstNode *d = program->as.block.stmts[i];
        if (!d || (d->kind != AST_VAR_DECL && d->kind != AST_CONST_DECL)) continue;
        AstNode *in = d->as.var_decl.init;
        //allow const int = literal, including unary minus: const int B = -3
        if (d->as.var_decl.is_const && in) {
            if (in->kind == AST_INT_LIT) continue;
            if (in->kind == AST_UNARY && in->as.binary.op == TOK_MINUS) {
                AstNode *r = in->as.binary.right ? in->as.binary.right : in->as.binary.left;
                if (r && r->kind == AST_INT_LIT) {
                    in->kind = AST_INT_LIT;
                    in->as.int_val = -r->as.int_val;
                    in->type = type_new(TYPE_INT);
                    continue;
                }
            }
        }
        diag_error(c, d, "r3", "global variables are not supported yet (only 'const int' literals)");
    }


    for (int b = 0; b < SYMBOL_TABLE_SIZE; b++) {
        for (Symbol *s = c->symbols.buckets[b]; s; s = s->next) {
            if (!s->name) continue;
            if (s->kind != SYM_VAR && s->kind != SYM_CONST) continue;
            if (s->is_used) continue;
            if (s->node && s->node->line == 0) continue;
            if (s->name[0] == '_') continue;
            int line = s->node ? s->node->line : 0;
            int col  = s->node ? s->node->col  : 0;
            fprintf(stderr, "%s:%d:%d: warning (r7): unused variable '%s'\n",
                    c->filename ? c->filename : "<source>", line, col, s->name);
        }
    }

    return c->error_count == 0;
}
