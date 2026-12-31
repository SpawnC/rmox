//core.c
//symtab, type_assignable, shared semantic state.
//moral-error identifiers (e.g. NULL) rejected from core helpers.
#include "../compiler.h"
#include "internal.h"


Type *type_new(TypeKind kind) {
    Type *t = xmalloc(sizeof(Type));
    memset(t, 0, sizeof(Type));
    t->kind = kind;
    if (kind == TYPE_INT) t->width = 64;
    return t;
}

//normalized integer width in bits (int defaults to 64)
int type_int_width(const Type *t) {
    if (!t) return 64;
    if (t->kind == TYPE_CHAR || t->kind == TYPE_BOOL) return 8;
    if (t->kind != TYPE_INT) return 64;
    return t->width > 0 ? t->width : 64;
}

int g_in_gc_func = 0;
const char *g_current_func_name = NULL;
int is_voidptr_type(Type *t) {
    return t && t->kind == TYPE_PTR && t->base && t->base->kind == TYPE_VOID;
}

int is_func_ptr_type(Type *t) {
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
        case TYPE_INT:
            return type_int_width(a) == type_int_width(b) &&
                   (a->is_unsigned != 0) == (b->is_unsigned != 0);
        default:
            return true;
    }
}

//assignment compatibility: func decays to matching func ptr; any/voidptr <-> any ptr
int type_assignable(Type *dst, Type *src) {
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
        case TYPE_INT:
            if (t->is_unsigned) {
                if (t->width == 8) return "u8";
                if (t->width == 16) return "u16";
                if (t->width == 32) return "u32";
                return "u64";
            }
            if (t->width == 8) return "i8";
            if (t->width == 16) return "i16";
            if (t->width == 32) return "i32";
            if (t->width == 64) return "i64";
            return "int";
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

void symtab_init(SymbolTable *st) {
    memset(st, 0, sizeof(*st));
    st->depth = 0;
}

void symtab_push(SymbolTable *st) {
    st->depth++;
}

void symtab_pop(SymbolTable *st) {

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

Symbol *symtab_lookup(SymbolTable *st, const char *name) {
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

Symbol *symtab_insert(Compiler *c, SymbolTable *st, const char *name,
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


Type *analyze_expr(Compiler *c, AstNode *node);

char **fn_names;
int fn_names_n, fn_names_cap, loop_depth, switch_depth;

//returns a fresh name if `name` was already declared in the current function
char *unique_local(const char *name) {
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
void resolve_type(Compiler *c, Type *t) {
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

int is_scalar_num(const Type *t) {
    return t && (t->kind == TYPE_INT || t->kind == TYPE_CHAR || t->kind == TYPE_BOOL ||
                 t->kind == TYPE_ENUM || t->kind == TYPE_FLOAT || t->kind == TYPE_DOUBLE);
}

int body_has_return(AstNode *n) {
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

void analyze_stmt(Compiler *c, AstNode *node);
const AstNode *top_level;

int declared_at_top(const char *name) {
    for (int i = 0; top_level && i < top_level->as.block.stmt_count; i++) {
        const AstNode *d = top_level->as.block.stmts[i];
        if (!d) continue;
        const char *n = d->kind == AST_STRUCT_DECL ? d->as.struct_decl.name
                      : d->kind == AST_ENUM_DECL ? d->as.enum_decl.name : NULL;
        if (n && strcmp(n, name) == 0) return 1;
    }
    return 0;
}

void check_type_name(Compiler *c, AstNode *node, const Type *t) {
    while (t && (t->kind == TYPE_PTR || t->kind == TYPE_ARRAY)) t = t->base;
    if (!t || t->kind != TYPE_STRUCT || !t->name) return;
    Symbol *st = symtab_lookup(&c->symbols, t->name);
    if (st && st->type && (st->type->kind == TYPE_STRUCT || st->type->kind == TYPE_ENUM ||
                           st->kind == SYM_TYPEDEF))
        return;
    if (declared_at_top(t->name)) return;
    diag_error(c, node, "r2", "unknown type '%s'", t->name);
}
