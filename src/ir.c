//ir.c
#include "ir.h"
#include "rmox_float.h"
#include <stdarg.h>

static void mod_init(IrModule *m) {
    memset(m, 0, sizeof(*m));
}

static int mod_string(IrModule *m, const char *s) {
    if (!s) s = "";
    for (int i = 0; i < m->string_count; i++) {
        if (strcmp(m->strings[i], s) == 0) return i;
    }
    m->strings = xrealloc(m->strings, sizeof(char*) * (m->string_count + 1));
    m->strings[m->string_count] = strndup_own(s, strlen(s));
    return m->string_count++;
}

static IrFunc *mod_add_func(IrModule *m, const char *name) {
    m->funcs = xrealloc(m->funcs, sizeof(IrFunc) * (m->func_count + 1));
    IrFunc *f = &m->funcs[m->func_count++];
    memset(f, 0, sizeof(*f));
    f->name = strndup_own(name, strlen(name));
    return f;
}

static void func_emit(IrFunc *f, IrOp op, int dst, int a, int b, int64_t imm, const char *name) {
    if (f->inst_count >= f->inst_cap) {
        f->inst_cap = f->inst_cap ? f->inst_cap * 2 : 64;
        f->insts = xrealloc(f->insts, sizeof(IrInst) * (size_t)f->inst_cap);
    }
    IrInst *in = &f->insts[f->inst_count++];
    memset(in, 0, sizeof(*in));
    in->op = op;
    in->dst = dst;
    in->a = a;
    in->b = b;
    in->imm = imm;
    in->name = name ? strndup_own(name, strlen(name)) : NULL;
}

static int new_vreg(IrFunc *f) {
    return f->n_vregs++;
}

static int next_label_id = 1;
static char *rf_names[256];
static int rf_nfields[256];
static int rf_n;
static void rf_register(const char *name, int nf) {
    if (!name || rf_n >= 256) return;
    for (int i = 0; i < rf_n; i++)
        if (rf_names[i] && strcmp(rf_names[i], name) == 0) {
            rf_nfields[i] = nf;
            return;
        }
    rf_names[rf_n] = strndup_own(name, strlen(name));
    rf_nfields[rf_n++] = nf;
}
static int rf_lookup(const char *name) {
    if (!name) return 0;
    for (int i = 0; i < rf_n; i++)
        if (rf_names[i] && strcmp(rf_names[i], name) == 0)
            return rf_nfields[i];
    return 0;
}

static int new_label(void) { return next_label_id++; }


#define MAX_IR_LOCALS 128
static char *loc_names[MAX_IR_LOCALS];
static int   loc_regs[MAX_IR_LOCALS];
static int   loc_count;

static void locals_clear(void) {
    for (int i = 0; i < loc_count; i++) {
        free(loc_names[i]);
        loc_names[i] = NULL;
    }
    loc_count = 0;
}

static int local_get(IrFunc *f, const char *name) {
    for (int i = 0; i < loc_count; i++) {
        if (loc_names[i] && strcmp(loc_names[i], name) == 0)
            return loc_regs[i];
    }
    if (loc_count >= MAX_IR_LOCALS) return new_vreg(f);
    int r = new_vreg(f);
    loc_names[loc_count] = strndup_own(name, strlen(name));
    loc_regs[loc_count] = r;
    loc_count++;
    return r;
}


#define MAX_IR_ARRAYS 32
static char *arr_names[MAX_IR_ARRAYS];
static int   arr_base[MAX_IR_ARRAYS];
static int   arr_len[MAX_IR_ARRAYS];
static int   arr_count;

static void arrays_clear(void) {
    for (int i = 0; i < arr_count; i++) {
        free(arr_names[i]);
        arr_names[i] = NULL;
    }
    arr_count = 0;
}

static int array_find(const char *name, int *base_out, int *len_out) {
    if (!name) return 0;
    for (int i = 0; i < arr_count; i++) {
        if (arr_names[i] && strcmp(arr_names[i], name) == 0) {
            if (base_out) *base_out = arr_base[i];
            if (len_out) *len_out = arr_len[i];
            return 1;
        }
    }
    return 0;
}

static void array_bind(IrFunc *f, const char *name, int n) {
    if (!f || !name || n <= 0 || n > 64 || arr_count >= MAX_IR_ARRAYS) return;


    int first = new_vreg(f);
    for (int i = 1; i < n; i++)
        (void)new_vreg(f);
    int base = first + n - 1;
    for (int i = 0; i < n; i++)
        func_emit(f, IR_IMM, base - i, -1, -1, 0, NULL);
    arr_names[arr_count] = strndup_own(name, strlen(name));
    arr_base[arr_count] = base;
    arr_len[arr_count] = n;
    arr_count++;
}


#define MAX_IR_FIELDS 128
static char *fld_keys[MAX_IR_FIELDS];
static int   fld_regs[MAX_IR_FIELDS];
static int   fld_count;

static void fields_clear(void) {
    for (int i = 0; i < fld_count; i++) {
        free(fld_keys[i]);
        fld_keys[i] = NULL;
    }
    fld_count = 0;
}

static void field_bind(const char *var, const char *field, int reg) {
    if (fld_count >= MAX_IR_FIELDS) return;
    char key[128];
    snprintf(key, sizeof key, "%s.%s", var, field);
    fld_keys[fld_count] = strndup_own(key, strlen(key));
    fld_regs[fld_count] = reg;
    fld_count++;
}

static int var_field_count(const char *var) {
    int n = 0;
    if (!var) return 0;
    size_t vl = strlen(var);
    for (int i = 0; i < fld_count; i++) {
        if (fld_keys[i] && strncmp(fld_keys[i], var, vl) == 0 && fld_keys[i][vl] == '.') n++;
    }
    return n;
}
static int field_lookup(const char *var, const char *field) {
    char key[128];
    snprintf(key, sizeof key, "%s.%s", var, field);
    for (int i = 0; i < fld_count; i++) {
        if (fld_keys[i] && strcmp(fld_keys[i], key) == 0)
            return fld_regs[i];
    }
    return -1;
}


#define MAX_TYPE_LAYOUTS 32
#define MAX_TYPE_FIELDS 16
static char *tl_names[MAX_TYPE_LAYOUTS];
static char *tl_fields[MAX_TYPE_LAYOUTS][MAX_TYPE_FIELDS];
static int   tl_nfields[MAX_TYPE_LAYOUTS];
static int   tl_count;

static void type_layout_add(const char *type_name, char **fields, int nfields) {
    if (!type_name || tl_count >= MAX_TYPE_LAYOUTS) return;
    for (int i = 0; i < tl_count; i++) {
        if (tl_names[i] && strcmp(tl_names[i], type_name) == 0) {

            tl_nfields[i] = nfields < MAX_TYPE_FIELDS ? nfields : MAX_TYPE_FIELDS;
            for (int j = 0; j < tl_nfields[i]; j++)
                tl_fields[i][j] = fields[j];
            return;
        }
    }
    int idx = tl_count++;
    tl_names[idx] = strndup_own(type_name, strlen(type_name));
    tl_nfields[idx] = nfields < MAX_TYPE_FIELDS ? nfields : MAX_TYPE_FIELDS;
    for (int j = 0; j < tl_nfields[idx]; j++)
        tl_fields[idx][j] = fields[j] ? strndup_own(fields[j], strlen(fields[j])) : strndup_own("f", 1);
}

static int type_layout_find(const char *type_name) {
    if (!type_name) return -1;
    for (int i = 0; i < tl_count; i++) {
        if (tl_names[i] && strcmp(tl_names[i], type_name) == 0)
            return i;
    }
    return -1;
}


static void ensure_struct_fields(IrFunc *f, const char *var, const char *type_name) {
    int ti = type_layout_find(type_name);
    if (ti < 0) {

        static const char *defs[] = {"x", "y", "z", "a"};
        for (int i = 0; i < 4; i++) {
            if (field_lookup(var, defs[i]) < 0) {
                int fr = new_vreg(f);
                field_bind(var, defs[i], fr);
                func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
            }
        }
        return;
    }
    for (int i = 0; i < tl_nfields[ti]; i++) {
        const char *fn = tl_fields[ti][i];
        if (field_lookup(var, fn) < 0) {
            int fr = new_vreg(f);
            field_bind(var, fn, fr);
            func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
        }
    }
}


#define MAX_ENUM_CONSTS 128
static char *enum_const_names[MAX_ENUM_CONSTS];
static int64_t enum_const_vals[MAX_ENUM_CONSTS];
static int enum_const_count;

static void enum_const_add(const char *name, int64_t val) {
    if (!name || enum_const_count >= MAX_ENUM_CONSTS) return;
    for (int i = 0; i < enum_const_count; i++) {
        if (enum_const_names[i] && strcmp(enum_const_names[i], name) == 0) {
            enum_const_vals[i] = val;
            return;
        }
    }
    enum_const_names[enum_const_count] = strndup_own(name, strlen(name));
    enum_const_vals[enum_const_count] = val;
    enum_const_count++;
}

static int enum_const_find(const char *name, int64_t *out) {
    if (!name) return 0;
    for (int i = 0; i < enum_const_count; i++) {
        if (enum_const_names[i] && strcmp(enum_const_names[i], name) == 0) {
            if (out) *out = enum_const_vals[i];
            return 1;
        }
    }
    return 0;
}


#define MAX_IR_LOOPS 32
static int loop_cont[MAX_IR_LOOPS];
static int loop_brk[MAX_IR_LOOPS];
static int loop_sp;


#define MAX_IR_DEFER 32
static AstNode *defer_nodes[MAX_IR_DEFER];
static int defer_n;


static int lower_expr(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);
static void lower_stmt(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);

static void lower_defers_from(Compiler *c, IrModule *m, IrFunc *f, int from) {
    for (int i = defer_n - 1; i >= from; i--) {
        if (defer_nodes[i])
            lower_stmt(c, m, f, defer_nodes[i]);
    }
}


static int const_eval(AstNode *node, int64_t *out) {
    if (!node || !out) return 0;
    switch (node->kind) {
        case AST_INT_LIT:  *out = node->as.int_val; return 1;
        case AST_CHAR_LIT: *out = (unsigned char)node->as.char_val; return 1;
        case AST_BOOL_LIT: *out = node->as.bool_val ? 1 : 0; return 1;
        case AST_NULL:     *out = 0; return 1;
        case AST_UNARY: {
            AstNode *op = node->as.binary.left ? node->as.binary.left : node->as.binary.right;
            int64_t v;
            if (!const_eval(op, &v)) return 0;
            if (node->as.binary.op == TOK_MINUS) { *out = -v; return 1; }
            if (node->as.binary.op == TOK_NOT || node->as.binary.op == TOK_BANG) {
                *out = v ? 0 : 1; return 1;
            }
            if (node->as.binary.op == TOK_TILDE) { *out = ~v; return 1; }
            return 0;
        }
        case AST_BINARY: {
            int64_t a, b;
            if (!const_eval(node->as.binary.left, &a)) return 0;
            if (!const_eval(node->as.binary.right, &b)) return 0;
            switch (node->as.binary.op) {
                case TOK_PLUS:  *out = a + b; return 1;
                case TOK_MINUS: *out = a - b; return 1;
                case TOK_STAR:  *out = a * b; return 1;
                case TOK_SLASH: if (b == 0) return 0; *out = a / b; return 1;
                case TOK_PERCENT: if (b == 0) return 0; *out = a % b; return 1;
                case TOK_EQEQ: *out = (a == b); return 1;
                case TOK_NEQ:  *out = (a != b); return 1;
                case TOK_LT:   *out = (a < b); return 1;
                case TOK_LTE:  *out = (a <= b); return 1;
                case TOK_GT:   *out = (a > b); return 1;
                case TOK_GTE:  *out = (a >= b); return 1;
                case TOK_AND:  *out = (a && b) ? 1 : 0; return 1;
                case TOK_OR:   *out = (a || b) ? 1 : 0; return 1;
                case TOK_AMP:  *out = a & b; return 1;
                case TOK_PIPE: *out = a | b; return 1;
                case TOK_CARET_BIT: *out = a ^ b; return 1;
                case TOK_CARET: *out = a ^ b; return 1;
                case TOK_LSHIFT:
                    if (b < 0 || b >= 64) return 0;
                    *out = (int64_t)((uint64_t)a << (unsigned)b);
                    return 1;
                case TOK_RSHIFT:
                    if (b < 0 || b >= 64) return 0;
                    *out = a >> b;
                    return 1;
                default: return 0;
            }
        }
        default: return 0;
    }
}

static int lower_expr(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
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
            float_pool_add_bits(bits);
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
            /* bare function name used as value → address of function */
            if (node->type && node->type->kind == TYPE_FUNC && node->as.name) {
                int r = new_vreg(f);
                func_emit(f, IR_LEA_FUNC, r, -1, -1, 0, node->as.name);
                return r;
            }
            return local_get(f, node->as.name);
        }
        case AST_SIZEOF: {
            long long sz = 8;
            Type *t = node->type;
            if (t) {
                switch (t->kind) {
                    case TYPE_CHAR: case TYPE_BOOL: sz = 1; break;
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
            if (node->as.access.object && node->as.access.object->kind == AST_IDENT &&
                node->as.access.member) {
                const char *vname = node->as.access.object->as.name;
                int fr = field_lookup(vname, node->as.access.member);
                if (fr >= 0) return fr;

                fr = new_vreg(f);
                field_bind(vname, node->as.access.member, fr);
                func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                return fr;
            }
            return lower_expr(c, m, f, node->as.access.object);
        }
        case AST_INDEX: {

            if (node->as.access.object && node->as.access.object->kind == AST_IDENT) {
                int base = 0, alen = 0;
                if (array_find(node->as.access.object->as.name, &base, &alen)) {
                    if (node->as.access.index && node->as.access.index->kind == AST_INT_LIT) {
                        long long idx = node->as.access.index->as.int_val;
                        if (idx >= 0 && idx < alen)
                            return base - (int)idx;
                        func_emit(f, IR_COMMENT, -1, -1, -1, 0, "array index out of bounds (const)");
                    }
                    int idxv = lower_expr(c, m, f, node->as.access.index);
                    int dst = new_vreg(f);

                    int ptr = new_vreg(f);
                    func_emit(f, IR_LEA_LOCAL, ptr, base, -1, 0, NULL);
                    int eight = new_vreg(f);
                    int off = new_vreg(f);
                    int addr = new_vreg(f);
                    func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                    func_emit(f, IR_MUL, off, idxv, eight, 0, NULL);
                    func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                    func_emit(f, IR_LOAD, dst, addr, 0, 0, NULL);
                    return dst;
                }
            }

            {
                int ptr = lower_expr(c, m, f, node->as.access.object);
                int idxv = lower_expr(c, m, f, node->as.access.index);
                int eight = new_vreg(f);
                int off = new_vreg(f);
                int addr = new_vreg(f);
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                func_emit(f, IR_MUL, off, idxv, eight, 0, NULL);
                func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                func_emit(f, IR_LOAD, dst, addr, 0, 0, NULL);
                return dst;
            }
        }
        case AST_BINARY: {
            TokenType op = node->as.binary.op;

            if (op == TOK_AND) {
                int dst = new_vreg(f);
                int falsy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_COPY, dst, L, -1, 0, NULL);
                func_emit(f, IR_JZ, -1, L, -1, falsy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_COPY, dst, R, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, falsy, NULL);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }
            if (op == TOK_OR) {
                int dst = new_vreg(f);
                int truthy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_COPY, dst, L, -1, 0, NULL);
                func_emit(f, IR_JNZ, -1, L, -1, truthy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_COPY, dst, R, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, truthy, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }

            if ((op == TOK_PLUS || op == TOK_MINUS) &&
                node->as.binary.left && node->as.binary.left->type &&
                node->as.binary.left->type->kind == TYPE_PTR) {
                int ptr = lower_expr(c, m, f, node->as.binary.left);
                int idx = lower_expr(c, m, f, node->as.binary.right);
                int eight = new_vreg(f);
                int off = new_vreg(f);
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                func_emit(f, IR_MUL, off, idx, eight, 0, NULL);
                func_emit(f, op == TOK_PLUS ? IR_ADD : IR_SUB, dst, ptr, off, 0, NULL);
                return dst;
            }

            if (node->as.binary.left && node->as.binary.right &&
                node->as.binary.left->kind == AST_INT_LIT &&
                node->as.binary.right->kind == AST_INT_LIT) {
                int64_t a = node->as.binary.left->as.int_val;
                int64_t b = node->as.binary.right->as.int_val;
                int64_t r = 0;
                int ok = 1;
                switch (op) {
                    case TOK_PLUS:  r = a + b; break;
                    case TOK_MINUS: r = a - b; break;
                    case TOK_STAR:  r = a * b; break;
                    case TOK_SLASH:
                        if (b == 0) ok = 0;
                        else r = a / b;
                        break;
                    case TOK_PERCENT:
                        if (b == 0) ok = 0;
                        else r = a % b;
                        break;
                    case TOK_EQEQ: r = (a == b); break;
                    case TOK_NEQ:  r = (a != b); break;
                    case TOK_LT:   r = (a < b); break;
                    case TOK_LTE:  r = (a <= b); break;
                    case TOK_GT:   r = (a > b); break;
                    case TOK_GTE:  r = (a >= b); break;
                    case TOK_AND:  r = (a && b) ? 1 : 0; break;
                    case TOK_OR:   r = (a || b) ? 1 : 0; break;
                    case TOK_AMP:  r = a & b; break;
                    case TOK_PIPE: r = a | b; break;
                    case TOK_CARET:
                    case TOK_CARET_BIT: r = a ^ b; break;
                    case TOK_LSHIFT:
                        if (b < 0 || b >= 64) ok = 0;
                        else r = (int64_t)((uint64_t)a << (unsigned)b);
                        break;
                    case TOK_RSHIFT:
                        if (b < 0 || b >= 64) ok = 0;
                        else r = a >> b;
                        break;
                    default: ok = 0; break;
                }
                if (ok) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, r, NULL);
                    return dst;
                }
            }
            /* float arithmetic / compare */
            {
                Type *lt = node->as.binary.left ? node->as.binary.left->type : NULL;
                Type *rt = node->as.binary.right ? node->as.binary.right->type : NULL;
                Type *nt = node->type;
                int lf = lt && (lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE);
                int rf = rt && (rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE);
                int nf = nt && (nt->kind == TYPE_FLOAT || nt->kind == TYPE_DOUBLE ||
                               nt->kind == TYPE_BOOL);
                if (lf || rf || (nf && (lf || rf))) {
                    /* const fold float op float */
                    if (node->as.binary.left && node->as.binary.right &&
                        (node->as.binary.left->kind == AST_FLOAT_LIT ||
                         node->as.binary.left->kind == AST_INT_LIT) &&
                        (node->as.binary.right->kind == AST_FLOAT_LIT ||
                         node->as.binary.right->kind == AST_INT_LIT)) {
                        double a = node->as.binary.left->kind == AST_FLOAT_LIT
                            ? node->as.binary.left->as.float_val
                            : (double)node->as.binary.left->as.int_val;
                        double b = node->as.binary.right->kind == AST_FLOAT_LIT
                            ? node->as.binary.right->as.float_val
                            : (double)node->as.binary.right->as.int_val;
                        int is_cmp = 0;
                        double r = 0;
                        int ok = 1;
                        switch (op) {
                            case TOK_PLUS: r = a + b; break;
                            case TOK_MINUS: r = a - b; break;
                            case TOK_STAR: r = a * b; break;
                            case TOK_SLASH:
                                if (b == 0.0) ok = 0;
                                else r = a / b;
                                break;
                            case TOK_EQEQ: is_cmp = 1; r = (a == b); break;
                            case TOK_NEQ:  is_cmp = 1; r = (a != b); break;
                            case TOK_LT:   is_cmp = 1; r = (a < b); break;
                            case TOK_LTE:  is_cmp = 1; r = (a <= b); break;
                            case TOK_GT:   is_cmp = 1; r = (a > b); break;
                            case TOK_GTE:  is_cmp = 1; r = (a >= b); break;
                            default: ok = 0; break;
                        }
                        if (ok) {
                            int dst = new_vreg(f);
                            if (is_cmp)
                                func_emit(f, IR_IMM, dst, -1, -1, (int64_t)r, NULL);
                            else {
                                uint32_t bits = float_bits_from_f64(r);
                                float_pool_add_bits(bits);
                                func_emit(f, IR_FIMM, dst, -1, -1, (int64_t)(uint64_t)bits, NULL);
                            }
                            return dst;
                        }
                    }
                    int L = lower_expr(c, m, f, node->as.binary.left);
                    int R = lower_expr(c, m, f, node->as.binary.right);
                    if (lt && !(lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE)) {
                        int t = new_vreg(f);
                        func_emit(f, IR_I2F, t, L, -1, 0, NULL);
                        L = t;
                    }
                    if (rt && !(rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE)) {
                        int t = new_vreg(f);
                        func_emit(f, IR_I2F, t, R, -1, 0, NULL);
                        R = t;
                    }
                    int dst = new_vreg(f);
                    IrOp iop = IR_FADD;
                    switch (op) {
                        case TOK_PLUS:  iop = IR_FADD; break;
                        case TOK_MINUS: iop = IR_FSUB; break;
                        case TOK_STAR:  iop = IR_FMUL; break;
                        case TOK_SLASH: iop = IR_FDIV; break;
                        case TOK_EQEQ:  iop = IR_FCMPEQ; break;
                        case TOK_NEQ:   iop = IR_FCMPNE; break;
                        case TOK_LT:    iop = IR_FCMPLT; break;
                        case TOK_LTE:   iop = IR_FCMPLE; break;
                        case TOK_GT:    iop = IR_FCMPGT; break;
                        case TOK_GTE:   iop = IR_FCMPGE; break;
                        default: iop = IR_FADD; break;
                    }
                    func_emit(f, iop, dst, L, R, 0, NULL);
                    return dst;
                }
            }
            int L = lower_expr(c, m, f, node->as.binary.left);
            int R = lower_expr(c, m, f, node->as.binary.right);
            int dst = new_vreg(f);
            IrOp iop = IR_ADD;
            switch (op) {
                case TOK_PLUS:  iop = IR_ADD; break;
                case TOK_MINUS: iop = IR_SUB; break;
                case TOK_STAR:  iop = IR_MUL; break;
                case TOK_SLASH: iop = IR_DIV; break;
                case TOK_PERCENT: iop = IR_MOD; break;
                case TOK_LSHIFT: iop = IR_SHL; break;
                case TOK_RSHIFT: iop = IR_SHR; break;
                case TOK_EQEQ:  iop = IR_CMPEQ; break;
                case TOK_NEQ:   iop = IR_CMPNE; break;
                case TOK_LT:    iop = IR_CMPLT; break;
                case TOK_LTE:   iop = IR_CMPLE; break;
                case TOK_GT:    iop = IR_CMPGT; break;
                case TOK_GTE:   iop = IR_CMPGE; break;
                default: iop = IR_ADD; break;
            }
            func_emit(f, iop, dst, L, R, 0, NULL);
            return dst;
        }
        case AST_DEREF: {

            AstNode *p = node->as.access.object;
            int ptr = lower_expr(c, m, f, p);
            int r = new_vreg(f);
            func_emit(f, IR_LOAD, r, ptr, 0, 0, NULL);
            return r;
        }
        case AST_UNARY: {
            AstNode *operand = node->as.binary.left ? node->as.binary.left : node->as.binary.right;

            if (node->as.binary.op == TOK_AMP && operand && operand->kind == AST_IDENT) {
                /* &function → function address */
                if (operand->type && operand->type->kind == TYPE_FUNC && operand->as.name) {
                    int r = new_vreg(f);
                    func_emit(f, IR_LEA_FUNC, r, -1, -1, 0, operand->as.name);
                    return r;
                }
                int abase = 0, alen = 0;
                int lv;
                if (array_find(operand->as.name, &abase, &alen))
                    lv = abase;
                else
                    lv = local_get(f, operand->as.name);
                int r = new_vreg(f);
                func_emit(f, IR_LEA_LOCAL, r, lv, -1, 0, NULL);
                return r;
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
                float_pool_add_bits(bits);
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
            } else if (node->as.binary.op == TOK_NOT || node->as.binary.op == TOK_BANG) {
                func_emit(f, IR_NOT, dst, src, -1, 0, NULL);
            } else if (node->as.binary.op == TOK_BANG_BANG) {

                int ok = new_label();
                func_emit(f, IR_COPY, dst, src, -1, 0, NULL);
                func_emit(f, IR_JNZ, -1, dst, -1, ok, NULL);

                func_emit(f, IR_IMM, dst, -1, -1, 1, NULL);
                func_emit(f, IR_CALL, dst, -1, -1, 0, "__rmox_exit");
                func_emit(f, IR_LABEL, -1, -1, -1, ok, NULL);
            } else if (node->as.binary.op == TOK_INC || node->as.binary.op == TOK_DEC) {
                int one = new_vreg(f);
                func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                func_emit(f, node->as.binary.op == TOK_INC ? IR_ADD : IR_SUB, dst, src, one, 0, NULL);
                if (operand && operand->kind == AST_IDENT) {
                    int lr = local_get(f, operand->as.name);
                    func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
                } else if (operand && operand->kind == AST_MEMBER &&
                           operand->as.access.object &&
                           operand->as.access.object->kind == AST_IDENT &&
                           operand->as.access.member) {
                    int fr = field_lookup(operand->as.access.object->as.name,
                                          operand->as.access.member);
                    if (fr < 0) {
                        fr = new_vreg(f);
                        field_bind(operand->as.access.object->as.name,
                                   operand->as.access.member, fr);
                    }
                    func_emit(f, IR_COPY, fr, dst, -1, 0, NULL);
                }
            } else {
                func_emit(f, IR_COPY, dst, src, -1, 0, NULL);
            }
            return dst;
        }
        case AST_CALL: {
            const char *fname = "unknown";
            if (node->as.call.callee && node->as.call.callee->kind == AST_IDENT)
                fname = node->as.call.callee->as.name;

            if (fname && strcmp(fname, "strlen") == 0 && node->as.call.arg_count == 1 &&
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

            if (fname && strcmp(fname, "strcmp") == 0 && node->as.call.arg_count == 2 &&
                node->as.call.args[0] && node->as.call.args[0]->kind == AST_STRING_LIT &&
                node->as.call.args[1] && node->as.call.args[1]->kind == AST_STRING_LIT) {
                const char *a = node->as.call.args[0]->as.str_val ? node->as.call.args[0]->as.str_val : "";
                const char *b = node->as.call.args[1]->as.str_val ? node->as.call.args[1]->as.str_val : "";
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, (int64_t)strcmp(a, b), NULL);
                return dst;
            }

            if (fname && strcmp(fname, "strbuf") == 0) {
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 0, "__rmox_strbuf_ptr");
                return dst;
            }

            if (fname && strcmp(fname, "len") == 0 && node->as.call.arg_count == 1) {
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
                if (n < 0 && arg && arg->kind == AST_IDENT && arg->as.name) {
                }
                if (n >= 0) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, n, NULL);
                    return dst;
                }
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                return dst;
            }

            if (fname && strcmp(fname, "abs") == 0 && node->as.call.arg_count == 1) {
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

            if (fname && (strcmp(fname, "min") == 0 || strcmp(fname, "max") == 0) &&
                node->as.call.arg_count == 2) {
                int64_t a, b;
                if (const_eval(node->as.call.args[0], &a) &&
                    const_eval(node->as.call.args[1], &b)) {
                    int dst = new_vreg(f);
                    long long r = (fname[1] == 'i')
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
                if (fname[1] == 'i')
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

            int abi = 0;
            int n = node->as.call.arg_count;
            for (int i = 0; i < n; i++) {
                AstNode *arg = node->as.call.args[i];
                Type *at = arg ? arg->type : NULL;
                if (arg && arg->kind == AST_IDENT && arg->as.name && var_field_count(arg->as.name) > 0) {
                    const char *tn = (at && at->kind == TYPE_STRUCT && at->name) ? at->name : NULL;
                    int ti = tn ? type_layout_find(tn) : -1;
                    if (ti < 0) ti = type_layout_find("Point");
                    if (ti >= 0) {
                        for (int j = 0; j < tl_nfields[ti]; j++) {
                            int fr = field_lookup(arg->as.name, tl_fields[ti][j]);
                            if (fr < 0) fr = new_vreg(f);
                            func_emit(f, IR_ARG, -1, fr, -1, abi++, NULL);
                        }
                        continue;
                    }
                    int fx = field_lookup(arg->as.name, "x");
                    int fy = field_lookup(arg->as.name, "y");
                    if (fx >= 0) func_emit(f, IR_ARG, -1, fx, -1, abi++, NULL);
                    if (fy >= 0) func_emit(f, IR_ARG, -1, fy, -1, abi++, NULL);
                    if (fx >= 0 || fy >= 0) continue;
                }
                if (arg && arg->kind == AST_STRUCT_LIT && at && at->kind == TYPE_STRUCT && at->name) {
                    int ti = type_layout_find(at->name);
                    int nfields = ti >= 0 ? tl_nfields[ti] : arg->as.block.stmt_count;
                    for (int j = 0; j < nfields; j++) {
                        int fr = new_vreg(f);
                        if (j < arg->as.block.stmt_count && arg->as.block.stmts[j]) {
                            int v = lower_expr(c, m, f, arg->as.block.stmts[j]);
                            func_emit(f, IR_COPY, fr, v, -1, 0, NULL);
                        } else {
                            func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
                        }
                        func_emit(f, IR_ARG, -1, fr, -1, abi++, NULL);
                    }
                    continue;
                }
                int ar = lower_expr(c, m, f, arg);
                func_emit(f, IR_ARG, -1, ar, -1, abi++, NULL);
            }
            int dst = new_vreg(f);
            /* indirect call through function pointer */
            Type *ct = node->as.call.callee ? node->as.call.callee->type : NULL;
            int is_fptr = ct && ct->kind == TYPE_PTR && ct->base && ct->base->kind == TYPE_FUNC;
            if (is_fptr || (node->as.call.callee && node->as.call.callee->kind != AST_IDENT)) {
                int fp = lower_expr(c, m, f, node->as.call.callee);
                func_emit(f, IR_CALL_INDIRECT, dst, fp, -1, abi, NULL);
            } else {
                func_emit(f, IR_CALL, dst, -1, -1, abi, fname);
            }
            return dst;
        }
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

            func_emit(f, IR_COMMENT, -1, -1, -1, 0, "spawn");
            AstNode *e = node->as.ret_expr;
            int handle = new_vreg(f);
            if (e && e->kind == AST_CALL) {
                int slot = new_vreg(f);
                func_emit(f, IR_CALL, slot, -1, -1, 0, "__rmox_task_reserve");
                int pid = new_vreg(f);
                func_emit(f, IR_CALL, pid, -1, -1, 0, "__rmox_fork");
                int is_child = new_label();
                int done = new_label();
                func_emit(f, IR_JZ, -1, pid, -1, is_child, NULL);

                func_emit(f, IR_ARG, -1, slot, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, pid, -1, 1, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 2, "__rmox_task_set_pid");
                func_emit(f, IR_COPY, handle, slot, -1, 0, NULL);
                func_emit(f, IR_JMP, -1, -1, -1, done, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, is_child, NULL);
                int rv = lower_expr(c, m, f, e);
                func_emit(f, IR_ARG, -1, slot, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, rv, -1, 1, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 2, "__rmox_task_set_val");
                {
                    int z = new_vreg(f);
                    func_emit(f, IR_IMM, z, -1, -1, 0, NULL);
                    func_emit(f, IR_CALL, z, -1, -1, 0, "__rmox_exit");
                }
                func_emit(f, IR_LABEL, -1, -1, -1, done, NULL);
            } else if (e) {
                int rv = lower_expr(c, m, f, e);
                func_emit(f, IR_ARG, -1, rv, -1, 0, NULL);
                func_emit(f, IR_CALL, handle, -1, -1, 1, "__rmox_task_done");
            } else {
                func_emit(f, IR_IMM, handle, -1, -1, 0, NULL);
            }
            return handle;
        }
        case AST_ASSIGN: {
            int val = lower_expr(c, m, f, node->as.assign.value);
            AstNode *tgt = node->as.assign.target;
            Type *tt = tgt ? tgt->type : NULL;
            Type *vt = node->as.assign.value ? node->as.assign.value->type : NULL;
            if (tt && vt) {
                int tf = (tt->kind == TYPE_FLOAT || tt->kind == TYPE_DOUBLE);
                int vf = (vt->kind == TYPE_FLOAT || vt->kind == TYPE_DOUBLE);
                if (tf && !vf) {
                    int t = new_vreg(f);
                    func_emit(f, IR_I2F, t, val, -1, 0, NULL);
                    val = t;
                } else if (!tf && vf) {
                    int t = new_vreg(f);
                    func_emit(f, IR_F2I, t, val, -1, 0, NULL);
                    val = t;
                }
            }
            if (tgt && tgt->kind == AST_IDENT) {
                int lr = local_get(f, tgt->as.name);
                TokenType op = node->as.assign.op;
                if (op != TOK_EQ) {
                    int cur = lr;
                    int dst = new_vreg(f);
                    int use_f = tt && (tt->kind == TYPE_FLOAT || tt->kind == TYPE_DOUBLE);
                    IrOp iop = use_f ? IR_FADD : IR_ADD;
                    if (op == TOK_MINUS_EQ) iop = use_f ? IR_FSUB : IR_SUB;
                    else if (op == TOK_STAR_EQ) iop = use_f ? IR_FMUL : IR_MUL;
                    else if (op == TOK_SLASH_EQ) iop = use_f ? IR_FDIV : IR_DIV;
                    else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
                    else if (op == TOK_LSHIFT_EQ) iop = IR_SHL;
                    else if (op == TOK_RSHIFT_EQ) iop = IR_SHR;
                    func_emit(f, iop, dst, cur, val, 0, NULL);
                    func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
                    return lr;
                }
                func_emit(f, IR_COPY, lr, val, -1, 0, NULL);
                return lr;
            }

            if (tgt && (tgt->kind == AST_DEREF ||
                        (tgt->kind == AST_UNARY && tgt->as.binary.op == TOK_STAR))) {
                AstNode *pnode = (tgt->kind == AST_DEREF)
                    ? tgt->as.access.object
                    : (tgt->as.binary.left ? tgt->as.binary.left : tgt->as.binary.right);
                int ptr = lower_expr(c, m, f, pnode);
                func_emit(f, IR_STORE, -1, ptr, val, 0, strndup_own("ptr", 3));
                return val;
            }

            if (tgt && tgt->kind == AST_INDEX &&
                !(tgt->as.access.object && tgt->as.access.object->kind == AST_IDENT &&
                  array_find(tgt->as.access.object->as.name, NULL, NULL))) {
                int ptr = lower_expr(c, m, f, tgt->as.access.object);
                int idxv = lower_expr(c, m, f, tgt->as.access.index);
                int eight = new_vreg(f);
                int off = new_vreg(f);
                int addr = new_vreg(f);
                func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                func_emit(f, IR_MUL, off, idxv, eight, 0, NULL);
                func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                func_emit(f, IR_STORE, -1, addr, val, 0, strndup_own("ptr", 3));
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
                TokenType op = node->as.assign.op;
                if (op != TOK_EQ) {
                    int dst = new_vreg(f);
                    IrOp iop = IR_ADD;
                    if (op == TOK_MINUS_EQ) iop = IR_SUB;
                    else if (op == TOK_STAR_EQ) iop = IR_MUL;
                    else if (op == TOK_SLASH_EQ) iop = IR_DIV;
                    else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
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
                    int ptr = new_vreg(f);
                    func_emit(f, IR_LEA_LOCAL, ptr, base, -1, 0, NULL);
                    int eight = new_vreg(f);
                    int off = new_vreg(f);
                    int addr = new_vreg(f);
                    func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                    func_emit(f, IR_MUL, off, idxv, eight, 0, NULL);
                    func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                    func_emit(f, IR_STORE, -1, addr, val, 0, strndup_own("ptr", 3));
                    return val;
                }
            }
            return val;
        }
        default: {
            int r = new_vreg(f);
            func_emit(f, IR_IMM, r, -1, -1, 0, NULL);
            return r;
        }
    }
}

static void lower_stmt(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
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
                array_bind(f, node->as.var_decl.name, n);

                if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                    int base = 0, alen = 0;
                    if (array_find(node->as.var_decl.name, &base, &alen)) {
                        AstNode *lit = node->as.var_decl.init;
                        int cnt = lit->as.block.stmt_count < alen ? lit->as.block.stmt_count : alen;
                        for (int i = 0; i < cnt; i++) {
                            int v = lower_expr(c, m, f, lit->as.block.stmts[i]);
                            func_emit(f, IR_COPY, base - i, v, -1, 0, NULL);
                        }
                    }
                }
                break;
            }

            if (node->as.var_decl.init && node->as.var_decl.init->kind == AST_STRUCT_LIT) {
                AstNode *lit = node->as.var_decl.init;
                int ti = type_layout_find(type_name);
                static const char *defs[] = {"x","y","z","a","b","c","d","e"};
                for (int i = 0; i < lit->as.block.stmt_count; i++) {
                    char fname[32];
                    if (ti >= 0 && i < tl_nfields[ti] && tl_fields[ti][i])
                        snprintf(fname, sizeof fname, "%s", tl_fields[ti][i]);
                    else if (i < 8)
                        snprintf(fname, sizeof fname, "%s", defs[i]);
                    else
                        snprintf(fname, sizeof fname, "f%d", i);
                    int fr = field_lookup(node->as.var_decl.name, fname);
                    if (fr < 0) {
                        fr = new_vreg(f);
                        field_bind(node->as.var_decl.name, fname, fr);
                    }
                    int v = lower_expr(c, m, f, lit->as.block.stmts[i]);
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
                    for (int ai = 0; ai < n; ai++) {
                        int ar = lower_expr(c, m, f, call->as.call.args[ai]);
                        func_emit(f, IR_ARG, -1, ar, -1, ai, NULL);
                    }
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, n, cn ? cn : "unknown");
                    ensure_struct_fields(f, node->as.var_decl.name, type_name);
                    int ti = type_layout_find(type_name);
                    if (ti >= 0 && tl_nfields[ti] > 0) {
                        int f0 = field_lookup(node->as.var_decl.name, tl_fields[ti][0]);
                        func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                        if (tl_nfields[ti] > 1) {
                            int f1 = field_lookup(node->as.var_decl.name, tl_fields[ti][1]);
                            func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
                        }
                    }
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
                    for (int ai = 0; ai < n; ai++) {
                        AstNode *arg = call->as.call.args[ai];
                        int ar = lower_expr(c, m, f, arg);
                        func_emit(f, IR_ARG, -1, ar, -1, ai, NULL);
                    }
                    int dst = new_vreg(f);
                    func_emit(f, IR_CALL, dst, -1, -1, n, cn ? cn : "unknown");
                    ensure_struct_fields(f, node->as.var_decl.name, type_name);
                    int ti2 = type_layout_find(type_name);
                    if (ti2 >= 0 && tl_nfields[ti2] > 0) {
                        int f0 = field_lookup(node->as.var_decl.name, tl_fields[ti2][0]);
                        func_emit(f, IR_COPY, f0, dst, -1, 0, NULL);
                        if (tl_nfields[ti2] > 1 && rf_lookup(cn) > 1) {
                            int f1 = field_lookup(node->as.var_decl.name, tl_fields[ti2][1]);

                            func_emit(f, IR_COMMENT, f1, -1, -1, 1, "__capture_rdx");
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
            if (loop_sp < MAX_IR_LOOPS) {
                loop_cont[loop_sp] = start;
                loop_brk[loop_sp] = end;
                loop_sp++;
            }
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
            if (loop_sp < MAX_IR_LOOPS) {
                loop_cont[loop_sp] = cont;
                loop_brk[loop_sp] = end;
                loop_sp++;
            }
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
            if (loop_sp < MAX_IR_LOOPS) {
                loop_cont[loop_sp] = cont;
                loop_brk[loop_sp] = end;
                loop_sp++;
            }
            func_emit(f, IR_LABEL, -1, -1, -1, start, NULL);
            int cmp = new_vreg(f);
            func_emit(f, IR_CMPLT, cmp, idx, limr, 0, NULL);
            func_emit(f, IR_JZ, -1, cmp, -1, end, NULL);

            if (is_array) {
                int elem = new_vreg(f);
                /* IR_LOAD with b=alen, imm=abase, a=idx → bounds-checked slot load */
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

            if (loop_sp < MAX_IR_LOOPS) {
                loop_cont[loop_sp] = end;
                loop_brk[loop_sp] = end;
                loop_sp++;
            }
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
            if (loop_sp > 0)
                func_emit(f, IR_JMP, -1, -1, -1, loop_brk[loop_sp - 1], NULL);
            break;
        case AST_CONTINUE:
            if (loop_sp > 0)
                func_emit(f, IR_JMP, -1, -1, -1, loop_cont[loop_sp - 1], NULL);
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
                        if (f->ret_nfields > 1 && tl_nfields[ti] > 1)
                            v2 = field_lookup(re->as.name, tl_fields[ti][1]);
                    }
                } else if (f && f->ret_nfields > 0 && re->kind == AST_STRUCT_LIT) {

                    if (re->as.block.stmt_count > 0)
                        v = lower_expr(c, m, f, re->as.block.stmts[0]);
                    if (f->ret_nfields > 1 && re->as.block.stmt_count > 1)
                        v2 = lower_expr(c, m, f, re->as.block.stmts[1]);
                } else {
                    v = lower_expr(c, m, f, re);
                }
            }
            lower_defers_from(c, m, f, 0);
            defer_n = 0;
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


            if (f && f->is_gen) {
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
            if (node->as.asm_stmt.code)
                func_emit(f, IR_COMMENT, -1, -1, -1, 0, node->as.asm_stmt.code);
            break;

        case AST_FUNC_DECL: {
            IrFunc *nf = mod_add_func(m, node->as.func.name ? node->as.func.name : "fn");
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
                if (nflds > 2) nflds = 2;
                nf->ret_nfields = nflds;
                nf->ret_type_name = tn ? strndup_own(tn, strlen(tn)) : NULL;
                rf_register(node->as.func.name, nflds);
            }
            locals_clear();
            fields_clear();
            arrays_clear();
            loop_sp = 0;
            defer_n = 0;

            int abi_n = 0;
            for (int i = 0; i < node->as.func.param_count; i++) {
                const char *pname = node->as.func.param_names[i];
                Type *pt = node->as.func.param_types ? node->as.func.param_types[i] : NULL;
                if (pt && pt->kind == TYPE_STRUCT && pt->name) {
                    int ti = type_layout_find(pt->name);
                    if (ti < 0 && pt->field_count > 0) {
                        char *names[MAX_TYPE_FIELDS];
                        int nflds = pt->field_count < MAX_TYPE_FIELDS ? pt->field_count : MAX_TYPE_FIELDS;
                        for (int j = 0; j < nflds; j++)
                            names[j] = (char *)(pt->fields[j].name ? pt->fields[j].name : "f");
                        type_layout_add(pt->name, names, nflds);
                        ti = type_layout_find(pt->name);
                    }
                    if (ti >= 0) {
                        for (int j = 0; j < tl_nfields[ti]; j++) {
                            int fr = new_vreg(nf);
                            field_bind(pname, tl_fields[ti][j], fr);
                            abi_n++;
                        }
                        continue;
                    }
                }
                (void)local_get(nf, pname);
                abi_n++;
            }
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

            func_emit(f, IR_COMMENT, -1, -1, -1, 0, "throw");
            if (node->as.ret_expr) {
                int v = lower_expr(c, m, f, node->as.ret_expr);

                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                func_emit(f, IR_CALL, -1, -1, -1, 1, "print");
            }
            {
                int code = new_vreg(f);
                func_emit(f, IR_IMM, code, -1, -1, 1, NULL);
                func_emit(f, IR_CALL, code, -1, -1, 0, "__rmox_exit");
            }
            break;
        }
        case AST_IMPORT:
        case AST_EXPORT:
        case AST_TYPEDEF:
        case AST_MACRO_OVERRIDE:
            break;

        default:
            break;
    }
}

bool ir_lower(Compiler *c, AstNode *program, IrModule *out) {
    (void)c;
    mod_init(out);
    next_label_id = 1;
    rf_n = 0;
    locals_clear();
    fields_clear();
    loop_sp = 0;
    if (!program) return false;
    lower_stmt(c, out, NULL, program);


    return true;
}


bool ir_lower_program(Compiler *c, AstNode *program, IrModule *out);


static void emitf(FILE *out, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
}


static int slot_off(int vreg) {
    return -8 * (vreg + 1);
}


#define RA_NCALLER 4
#define RA_NCALLEE 5
#define RA_NREGS   (RA_NCALLER + RA_NCALLEE)

static const char *ra_names[RA_NREGS] = {
     "r10", "r11", "r8", "r9",
     "rbx", "r12", "r13", "r14", "r15"
};
static int ra_is_callee(int r) { return r >= RA_NCALLER; }

static int ir_uses_v(IrInst *in, int v) {
    if (v < 0) return 0;
    if (in->a == v) return 1;
    if (in->b == v && (in->op == IR_ADD || in->op == IR_SUB || in->op == IR_MUL ||
        in->op == IR_DIV || in->op == IR_MOD || in->op == IR_SHL || in->op == IR_SHR ||
        in->op == IR_CMPEQ || in->op == IR_CMPNE ||
        in->op == IR_CMPLT || in->op == IR_CMPLE || in->op == IR_CMPGT || in->op == IR_CMPGE ||
        in->op == IR_AND || in->op == IR_OR || in->op == IR_STORE ||
        in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV ||
        in->op == IR_FCMPEQ || in->op == IR_FCMPNE || in->op == IR_FCMPLT ||
        in->op == IR_FCMPLE || in->op == IR_FCMPGT || in->op == IR_FCMPGE))
        return 1;
    return 0;
}

static int ir_defs_v(IrInst *in, int v) {
    if (v < 0 || in->dst != v) return 0;
    switch (in->op) {
        case IR_IMM: case IR_COPY: case IR_ADD: case IR_SUB: case IR_MUL:
        case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR: case IR_NEG: case IR_NOT:
        case IR_CMPEQ: case IR_CMPNE: case IR_CMPLT: case IR_CMPLE:
        case IR_CMPGT: case IR_CMPGE: case IR_AND: case IR_OR:
        case IR_LEA_STR: case IR_LEA_LOCAL: case IR_LEA_FUNC: case IR_LOAD: case IR_CALL:
        case IR_CALL_INDIRECT:
        case IR_FIMM: case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
        case IR_FNEG: case IR_FCMPEQ: case IR_FCMPNE: case IR_FCMPLT:
        case IR_FCMPLE: case IR_FCMPGT: case IR_FCMPGE: case IR_I2F: case IR_F2I:
            return 1;
        default: return 0;
    }
}


static void ra_allocate(IrFunc *f, int *alloc, int *used_callee_mask, int *out_start, int *out_end) {
    int nv = f->n_vregs;
    *used_callee_mask = 0;
    for (int v = 0; v < nv; v++) alloc[v] = -1;
    if (nv <= 0) return;

    int *start = xmalloc(sizeof(int) * (size_t)nv);
    int *end = xmalloc(sizeof(int) * (size_t)nv);
    int *cross = xmalloc(sizeof(int) * (size_t)nv);
    for (int v = 0; v < nv; v++) {
        start[v] = -1;
        end[v] = -1;
        cross[v] = 0;
    }

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];
        for (int v = 0; v < nv; v++) {
            if (ir_defs_v(in, v) || ir_uses_v(in, v) ||
                (in->op == IR_ARG && in->a == v) ||
                (in->op == IR_RET && in->a == v) ||
                ((in->op == IR_JZ || in->op == IR_JNZ) && in->a == v)) {
                if (start[v] < 0) start[v] = i;
                end[v] = i;
            }
        }
    }
    for (int i = 0; i < f->inst_count; i++) {
        if (f->insts[i].op != IR_CALL) continue;
        for (int v = 0; v < nv; v++) {
            if (start[v] >= 0 && start[v] < i && end[v] > i)
                cross[v] = 1;
        }
    }

    for (int v = 0; v < f->n_params && v < nv; v++) {
        cross[v] = 1;
        start[v] = -1;
    }

    int *order = xmalloc(sizeof(int) * (size_t)nv);
    int nord = 0;
    for (int v = 0; v < nv; v++)
        if (start[v] >= 0) order[nord++] = v;

    for (int i = 0; i < nord; i++)
        for (int j = i + 1; j < nord; j++) {
            int si = start[order[i]], sj = start[order[j]];
            int li = end[order[i]] - start[order[i]];
            int lj = end[order[j]] - start[order[j]];
            if (sj < si || (sj == si && lj > li)) {
                int t = order[i]; order[i] = order[j]; order[j] = t;
            }
        }

    int active_r[RA_NREGS];
    int active_v[RA_NREGS];
    int nact = 0;

    for (int oi = 0; oi < nord; oi++) {
        int v = order[oi];

        for (int a = 0; a < nact; ) {
            if (end[active_v[a]] < start[v]) {
                active_r[a] = active_r[nact - 1];
                active_v[a] = active_v[nact - 1];
                nact--;
            } else a++;
        }


        int rlo = cross[v] ? RA_NCALLER : 0;
        int rhi = cross[v] ? RA_NREGS : RA_NCALLER;

        int chosen = -1;
        for (int pass = 0; pass < 2 && chosen < 0; pass++) {
            int lo = (pass == 0) ? rlo : 0;
            int hi = (pass == 0) ? rhi : RA_NREGS;
            if (pass == 1 && cross[v]) {

                lo = RA_NCALLER;
                hi = RA_NREGS;
            }
            for (int r = lo; r < hi; r++) {
                int busy = 0;
                for (int a = 0; a < nact; a++)
                    if (active_r[a] == r) { busy = 1; break; }
                if (!busy) { chosen = r; break; }
            }
        }

        if (chosen >= 0) {
            alloc[v] = chosen;
            if (ra_is_callee(chosen))
                *used_callee_mask |= (1 << (chosen - RA_NCALLER));
            active_r[nact] = chosen;
            active_v[nact] = v;
            nact++;
        }

    }

    if (out_start && out_end) {
        for (int v = 0; v < nv; v++) {
            out_start[v] = start[v];
            out_end[v] = end[v];
        }
    }
    free(start); free(end); free(cross); free(order);
}


static void ra_load(FILE *out, int *ra, int v, const char *dst) {
    if (v < 0) {
        emitf(out, "    xor %s, %s", dst, dst);
        return;
    }
    (void)ra;
    emitf(out, "    mov %s, [rbp%d]", dst, slot_off(v));
}

static void ra_store(FILE *out, int *ra, int v, const char *src) {
    if (v < 0) return;

    emitf(out, "    mov [rbp%d], %s", slot_off(v), src);
    if (ra && ra[v] >= 0)
        emitf(out, "    mov %s, %s", ra_names[ra[v]], src);
}

static void emit_func(FILE *out, IrFunc *f) {
    emitf(out, "");
    if (f->is_async)
        emitf(out, "; async function (runs synchronously in bootstrap)");
    if (f->is_gen)
        emitf(out, "; generator function");
    emitf(out, "global %s", f->name);
    emitf(out, "%s:", f->name);
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");

    int frame = f->n_vregs * 8 + 16;
    if (frame < 32) frame = 32;
    frame = (frame + 15) & ~15;
    emitf(out, "    sub rsp, %d", frame);
    emitf(out, "    ; frame %d bytes for %d vregs", frame, f->n_vregs);

    int *ra = NULL;
    int *ra_start = NULL;
    int *ra_end = NULL;
    int used_callee = 0;
    if (f->n_vregs > 0) {
        ra = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_start = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_end = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_allocate(f, ra, &used_callee, ra_start, ra_end);

        int nreg = 0;
        for (int v = 0; v < f->n_vregs; v++) if (ra[v] >= 0) nreg++;
        if (nreg > 0)
            emitf(out, "    ; regalloc: %d/%d vregs in regs (callee_mask=0x%x)",
                  nreg, f->n_vregs, used_callee);

        for (int ci = 0; ci < RA_NCALLEE; ci++) {
            if (used_callee & (1 << ci))
                emitf(out, "    push %s", ra_names[RA_NCALLER + ci]);
        }
    }


    static const char *arg_regs[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    for (int i = 0; i < f->n_params && i < 6; i++) {
        emitf(out, "    mov [rbp%d], %s", slot_off(i), arg_regs[i]);
    }


    if (f->is_gen) {
        emitf(out, "    ; --- generator resume ---");
        emitf(out, "    mov rax, [rel gen_%s_state]", f->name);
        emitf(out, "    test rax, rax");
        emitf(out, "    jz .L%s_body", f->name);

        for (int v = 0; v < f->n_vregs; v++) {
            emitf(out, "    mov rbx, [rel gen_%s_save + %d]", f->name, v * 8);
            emitf(out, "    mov [rbp%d], rbx", slot_off(v));
        }
        for (int yi = 0; yi < f->yield_count; yi++) {
            emitf(out, "    cmp rax, %d", yi + 1);
            emitf(out, "    je .L%d", f->yield_labels[yi]);
        }

        emitf(out, "    xor rax, rax");
        emitf(out, "    mov rsp, rbp");
        emitf(out, "    pop rbp");
        emitf(out, "    ret");
        emitf(out, ".L%s_body:", f->name);
    }


    int arg_buf[16];
    int arg_n = 0;
    int dead = 0;
    int rax_v = -1;

    int64_t *imm_of = NULL;
    unsigned char *imm_known = NULL;
    if (f->n_vregs > 0) {
        imm_of = xmalloc(sizeof(int64_t) * (size_t)f->n_vregs);
        imm_known = xmalloc((size_t)f->n_vregs);
        memset(imm_known, 0, (size_t)f->n_vregs);
    }
#define KILL_IMM(v) do { if ((v) >= 0 && (v) < f->n_vregs) imm_known[(v)] = 0; } while (0)
#define SET_IMM(v, val) do { if ((v) >= 0 && (v) < f->n_vregs) { imm_of[(v)] = (val); imm_known[(v)] = 1; } } while (0)

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];
        if (dead && in->op != IR_LABEL && in->op != IR_COMMENT)
            continue;
        if (in->op == IR_LABEL) {
            dead = 0;
            rax_v = -1;
            if (imm_known) memset(imm_known, 0, (size_t)f->n_vregs);
        }
        switch (in->op) {
            case IR_NOP:
                break;
            case IR_LABEL:
                emitf(out, ".L%d:", (int)in->imm);
                break;
            case IR_COMMENT:
                if (in->name && strcmp(in->name, "__capture_rdx") == 0 && in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rdx", slot_off(in->dst));
                    if (ra && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rdx", ra_names[ra[in->dst]]);
                } else if (in->name) {
                    emitf(out, "    ; %s", in->name);
                }
                break;
            case IR_IMM:
                if (in->imm == 0)
                    emitf(out, "    xor rax, rax");
                else
                    emitf(out, "    mov rax, %lld", (long long)in->imm);
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                SET_IMM(in->dst, in->imm);
                break;
            case IR_COPY:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                if (imm_known && in->a >= 0 && in->a < f->n_vregs && imm_known[in->a])
                    SET_IMM(in->dst, imm_of[in->a]);
                else
                    KILL_IMM(in->dst);
                break;
            case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR:
            case IR_CMPEQ: case IR_CMPNE: case IR_CMPLT: case IR_CMPLE:
            case IR_CMPGT: case IR_CMPGE: case IR_AND: case IR_OR: {
                int b_imm = (imm_known && in->b >= 0 && in->b < f->n_vregs && imm_known[in->b]);
                int64_t bval = b_imm ? imm_of[in->b] : 0;
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                if (!b_imm)
                    ra_load(out, ra, in->b, "rbx");
                switch (in->op) {
                    case IR_ADD:
                        if (b_imm) emitf(out, "    add rax, %lld", (long long)bval);
                        else emitf(out, "    add rax, rbx");
                        break;
                    case IR_SUB:
                        if (b_imm) emitf(out, "    sub rax, %lld", (long long)bval);
                        else emitf(out, "    sub rax, rbx");
                        break;
                    case IR_MUL:
                        if (b_imm) emitf(out, "    imul rax, %lld", (long long)bval);
                        else emitf(out, "    imul rax, rbx");
                        break;
                    case IR_DIV:
                        if (b_imm) {
                            if (bval == 0) emitf(out, "    jmp __rmox_div0");
                            else {
                                emitf(out, "    mov rbx, %lld", (long long)bval);
                                emitf(out, "    cqo");
                                emitf(out, "    idiv rbx");
                            }
                        } else {
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    jz __rmox_div0");
                            emitf(out, "    cqo");
                            emitf(out, "    idiv rbx");
                        }
                        break;
                    case IR_MOD:
                        if (b_imm) {
                            if (bval == 0) emitf(out, "    jmp __rmox_div0");
                            else {
                                emitf(out, "    mov rbx, %lld", (long long)bval);
                                emitf(out, "    cqo");
                                emitf(out, "    idiv rbx");
                                emitf(out, "    mov rax, rdx");
                            }
                        } else {
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    jz __rmox_div0");
                            emitf(out, "    cqo");
                            emitf(out, "    idiv rbx");
                            emitf(out, "    mov rax, rdx");
                        }
                        break;
                    case IR_SHL:
                        if (b_imm) {
                            emitf(out, "    mov rcx, %lld", (long long)(bval & 63));
                            emitf(out, "    shl rax, cl");
                        } else {
                            emitf(out, "    mov rcx, rbx");
                            emitf(out, "    shl rax, cl");
                        }
                        break;
                    case IR_SHR:
                        if (b_imm) {
                            emitf(out, "    mov rcx, %lld", (long long)(bval & 63));
                            emitf(out, "    sar rax, cl");
                        } else {
                            emitf(out, "    mov rcx, rbx");
                            emitf(out, "    sar rax, cl");
                        }
                        break;
                    case IR_CMPEQ:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    sete al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPNE:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setne al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPLT:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setl al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPLE:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setle al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPGT:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setg al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPGE:
                        if (b_imm) emitf(out, "    cmp rax, %lld", (long long)bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setge al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_AND:
                        if (!b_imm) {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    setne bl");
                            emitf(out, "    movzx rbx, bl");
                            emitf(out, "    and rax, rbx");
                        } else {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            if (!bval)
                                emitf(out, "    xor rax, rax");
                        }
                        break;
                    case IR_OR:
                        if (!b_imm) {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    setne bl");
                            emitf(out, "    movzx rbx, bl");
                            emitf(out, "    or rax, rbx");
                        } else if (bval) {
                            emitf(out, "    mov rax, 1");
                        } else {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                        }
                        break;
                    default: break;
                }
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                KILL_IMM(in->dst);
                break;
            }
            case IR_NEG:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    neg rax");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_NOT:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    sete al");
                emitf(out, "    movzx rax, al");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_LEA_STR:
                emitf(out, "    lea rax, [rel str_%d]", (int)in->imm);
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_JMP:
                emitf(out, "    jmp .L%d", (int)in->imm);
                rax_v = -1;
                break;
            case IR_JZ:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    jz .L%d", (int)in->imm);
                break;
            case IR_JNZ:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    jnz .L%d", (int)in->imm);
                break;
            case IR_ARG:
                if (arg_n < 16)
                    arg_buf[arg_n++] = in->a;
                break;
            case IR_CALL:
                if (in->name && strcmp(in->name, "__rmox_exit") == 0) {
                    emitf(out, "    mov rdi, 1");
                    emitf(out, "    mov rax, 60");
                    emitf(out, "    syscall");
                    rax_v = -1;
                } else {
                    static const char *regs[] = {"rdi","rsi","rdx","rcx","r8","r9"};
                    if (arg_n == 0)
                        emitf(out, "    xor rdi, rdi");
                    for (int a = 0; a < arg_n && a < 6; a++) {
                        if (a == 0 && rax_v == arg_buf[a])
                            emitf(out, "    mov rdi, rax");
                        else
                            ra_load(out, ra, arg_buf[a], regs[a]);
                    }

                    if (ra && ra_start && ra_end) {
                        for (int v = 0; v < f->n_vregs; v++) {
                            int r = ra[v];
                            if (r >= 0 && r < RA_NCALLER &&
                                ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                                emitf(out, "    mov [rbp%d], %s", slot_off(v), ra_names[r]);
                        }
                    }
                    emitf(out, "    call %s", in->name ? in->name : "unknown");
                    if (ra && ra_start && ra_end) {
                        for (int v = 0; v < f->n_vregs; v++) {
                            int r = ra[v];
                            if (r >= 0 && r < RA_NCALLER && v != in->dst &&
                                ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                                emitf(out, "    mov %s, [rbp%d]", ra_names[r], slot_off(v));
                        }
                    }
                    if (in->dst >= 0) {
                        emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                        if (ra && ra[in->dst] >= 0)
                            emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                        rax_v = in->dst;
                        KILL_IMM(in->dst);
                    } else {
                        rax_v = -1;
                    }
                }
                arg_n = 0;
                break;
            case IR_LEA_LOCAL:
                emitf(out, "    lea rax, [rbp%d]", slot_off(in->a));
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_LOAD: {
                int dst = in->dst;
                if (in->b > 0) {
                    int base = (int)in->imm;
                    int idxv = in->a;
                    int alen = in->b;
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    emitf(out, "    cmp rax, %d", alen);
                    emitf(out, "    jae __rmox_bounds");
                    emitf(out, "    cmp rax, 0");
                    emitf(out, "    jl __rmox_bounds");
                    emitf(out, "    imul rax, 8");
                    emitf(out, "    lea rbx, [rbp%d]", slot_off(base));
                    emitf(out, "    add rbx, rax");
                    emitf(out, "    mov rax, [rbx]");
                    ra_store(out, ra, dst, "rax");
                } else {
                    if (rax_v != in->a)
                        emitf(out, "    mov rax, [rbp%d]", slot_off(in->a));
                    if (in->imm != 0)
                        emitf(out, "    add rax, %lld", (long long)in->imm);
                    emitf(out, "    mov rax, [rax]");
                    ra_store(out, ra, dst, "rax");
                }
                rax_v = dst;
                break;
            }
            case IR_STORE: {
                int idxv = in->a;
                int val = in->b;
                if (in->name && strcmp(in->name, "ptr") == 0) {
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    emitf(out, "    mov rbx, [rbp%d]", slot_off(val));
                    emitf(out, "    mov [rax], rbx");
                } else {
                    int base = (int)in->imm;
                    int alen = in->name ? atoi(in->name) : 0;
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    if (alen > 0) {
                        emitf(out, "    cmp rax, %d", alen);
                        emitf(out, "    jae __rmox_bounds");
                        emitf(out, "    cmp rax, 0");
                        emitf(out, "    jl __rmox_bounds");
                    }
                    emitf(out, "    imul rax, 8");
                    emitf(out, "    lea rbx, [rbp%d]", slot_off(base));
                    emitf(out, "    sub rbx, rax");
                    emitf(out, "    mov rax, [rbp%d]", slot_off(val));
                    emitf(out, "    mov [rbx], rax");
                }
                rax_v = -1;
                break;
            }
            case IR_RET:
                if (f->is_gen)
                    emitf(out, "    mov qword [rel gen_%s_state], 0", f->name);
                if (in->imm >= 2 && in->a >= 0) {
                    ra_load(out, ra, in->a, "rax");
                    if (in->b >= 0)
                        ra_load(out, ra, in->b, "rdx");
                    else
                        emitf(out, "    xor rdx, rdx");
                } else if (in->a >= 0) {
                    if (rax_v != in->a)
                        ra_load(out, ra, in->a, "rax");
                } else {
                    emitf(out, "    xor rax, rax");
                }
                for (int ci = RA_NCALLEE - 1; ci >= 0; ci--) {
                    if (used_callee & (1 << ci))
                        emitf(out, "    pop %s", ra_names[RA_NCALLER + ci]);
                }
                emitf(out, "    mov rsp, rbp");
                emitf(out, "    pop rbp");
                emitf(out, "    ret");
                dead = 1;
                rax_v = -1;
                break;
            case IR_YIELD: {
                int resume = (int)in->imm;
                int yidx = 0;
                for (int yi = 0; yi < f->yield_count; yi++) {
                    if (f->yield_labels[yi] == resume) { yidx = yi + 1; break; }
                }
                emitf(out, "    ; --- yield → resume .L%d (state=%d) ---", resume, yidx);
                for (int v = 0; v < f->n_vregs; v++) {
                    emitf(out, "    mov rax, [rbp%d]", slot_off(v));
                    emitf(out, "    mov [rel gen_%s_save + %d], rax", f->name, v * 8);
                }
                emitf(out, "    mov qword [rel gen_%s_state], %d", f->name, yidx);
                if (in->a >= 0)
                    emitf(out, "    mov rax, [rbp%d]", slot_off(in->a));
                else
                    emitf(out, "    xor rax, rax");
                for (int ci = RA_NCALLEE - 1; ci >= 0; ci--) {
                    if (used_callee & (1 << ci))
                        emitf(out, "    pop %s", ra_names[RA_NCALLER + ci]);
                }
                emitf(out, "    mov rsp, rbp");
                emitf(out, "    pop rbp");
                emitf(out, "    ret");
                dead = 1;
                rax_v = -1;
                break;
            }
            case IR_FIMM: {
                uint32_t bits = (uint32_t)(uint64_t)in->imm;
                emitf(out, "    mov eax, 0x%08x", (unsigned)bits);
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
            case IR_FCMPEQ: case IR_FCMPNE: case IR_FCMPLT: case IR_FCMPLE:
            case IR_FCMPGT: case IR_FCMPGE: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                if (in->b >= 0) {
                    ra_load(out, ra, in->b, "rbx");
                    emitf(out, "    movd xmm1, ebx");
                } else {
                    emitf(out, "    pxor xmm1, xmm1");
                }
                switch (in->op) {
                    case IR_FADD: emitf(out, "    addss xmm0, xmm1"); break;
                    case IR_FSUB: emitf(out, "    subss xmm0, xmm1"); break;
                    case IR_FMUL: emitf(out, "    mulss xmm0, xmm1"); break;
                    case IR_FDIV:
                        emitf(out, "    divss xmm0, xmm1");
                        break;
                    case IR_FCMPEQ:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    sete al");
                        emitf(out, "    setnp ah");
                        emitf(out, "    and al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPNE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setne al");
                        emitf(out, "    setp ah");
                        emitf(out, "    or al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPLT:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setb al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPLE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setbe al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPGT:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    seta al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPGE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setae al");
                        emitf(out, "    movzx rax, al");
                        break;
                    default: break;
                }
                if (in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV) {
                    emitf(out, "    movd eax, xmm0");
                    emitf(out, "    mov eax, eax");
                }
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_FNEG: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                emitf(out, "    mov eax, 0x80000000");
                emitf(out, "    movd xmm1, eax");
                emitf(out, "    xorps xmm0, xmm1");
                emitf(out, "    movd eax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_I2F: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    cvtsi2ss xmm0, rax");
                emitf(out, "    movd eax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_F2I: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                emitf(out, "    cvttss2si rax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_LEA_FUNC: {
                const char *fn = in->name ? in->name : "unknown";
                emitf(out, "    lea rax, [rel %s]", fn);
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_CALL_INDIRECT: {
                /* args already set up via IR_ARG; callee address in vreg a */
                static const char *regs[] = {"rdi","rsi","rdx","rcx","r8","r9"};
                /* arg_buf filled by preceding IR_ARGs in emit loop — same as IR_CALL */
                if (arg_n == 0)
                    emitf(out, "    xor rdi, rdi");
                for (int a = 0; a < arg_n && a < 6; a++) {
                    if (a == 0 && rax_v == arg_buf[a])
                        emitf(out, "    mov rdi, rax");
                    else
                        ra_load(out, ra, arg_buf[a], regs[a]);
                }
                /* load callee last so args are not clobbered */
                if (in->a >= 0) {
                    if (rax_v != in->a)
                        ra_load(out, ra, in->a, "rax");
                } else {
                    emitf(out, "    xor rax, rax");
                }
                /* spill caller-saved that are live across call */
                if (ra && ra_start && ra_end) {
                    for (int v = 0; v < f->n_vregs; v++) {
                        int r = ra[v];
                        if (r >= 0 && r < RA_NCALLER &&
                            ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                            emitf(out, "    mov [rbp%d], %s", slot_off(v), ra_names[r]);
                    }
                }
                emitf(out, "    call rax");
                if (ra && ra_start && ra_end) {
                    for (int v = 0; v < f->n_vregs; v++) {
                        int r = ra[v];
                        if (r >= 0 && r < RA_NCALLER && v != in->dst &&
                            ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                            emitf(out, "    mov %s, [rbp%d]", ra_names[r], slot_off(v));
                    }
                }
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                arg_n = 0;
                break;
            }
            default:
                emitf(out, "    ; unhandled ir %d", (int)in->op);
                fprintf(stderr, "rmoxc: internal: unhandled IR op %d in emit\n", (int)in->op);
                break;
        }
    }
    free(imm_of);
    free(imm_known);
    free(ra);
    free(ra_start);
    free(ra_end);
#undef SET_IMM
}

bool ir_emit(Compiler *c, IrModule *mod, const char *out_path) {
    FILE *out = fopen(out_path, "w");
    if (!out) {
        fprintf(stderr, "cannot open %s\n", out_path);
        return false;
    }
    c->out = out;

    emitf(out, "; rMox IR-generated code");
    emitf(out, "bits 64");
    emitf(out, "default rel");
    emitf(out, "section .text");


    emitf(out, "__rmox_bounds:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    lea rsi, [rel __rmox_bounds_msg]");
    emitf(out, "    mov rdx, 22");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, 60");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    syscall");


    emitf(out, "__rmox_div0:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    lea rsi, [rel __rmox_div0_msg]");
    emitf(out, "    mov rdx, 16");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, 60");
    emitf(out, "    mov rdi, 3");
    emitf(out, "    syscall");


    emitf(out, "strlen:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rsi, rdi");
    emitf(out, "    xor rax, rax");
    emitf(out, ".strlen_loop:");
    emitf(out, "    cmp byte [rsi + rax], 0");
    emitf(out, "    je .strlen_done");
    emitf(out, "    inc rax");
    emitf(out, "    jmp .strlen_loop");
    emitf(out, ".strlen_done:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcmp:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, ".strcmp_loop:");
    emitf(out, "    mov al, [rdi]");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    cmp al, bl");
    emitf(out, "    jne .strcmp_diff");
    emitf(out, "    test al, al");
    emitf(out, "    jz .strcmp_eq");
    emitf(out, "    inc rdi");
    emitf(out, "    inc rsi");
    emitf(out, "    jmp .strcmp_loop");
    emitf(out, ".strcmp_eq:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    jmp .strcmp_end");
    emitf(out, ".strcmp_diff:");
    emitf(out, "    movzx eax, al");
    emitf(out, "    movzx ebx, bl");
    emitf(out, "    sub rax, rbx");
    emitf(out, ".strcmp_end:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcpy:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rax, rdi");
    emitf(out, ".strcpy_loop:");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    mov [rdi], bl");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test bl, bl");
    emitf(out, "    jnz .strcpy_loop");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcat:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rax, rdi");
    emitf(out, ".strcat_find:");
    emitf(out, "    cmp byte [rdi], 0");
    emitf(out, "    je .strcat_copy");
    emitf(out, "    inc rdi");
    emitf(out, "    jmp .strcat_find");
    emitf(out, ".strcat_copy:");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    mov [rdi], bl");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test bl, bl");
    emitf(out, "    jnz .strcat_copy");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "__rmox_strbuf_ptr:");
    emitf(out, "    lea rax, [rel __rmox_strbuf]");
    emitf(out, "    ret");


    emitf(out, "__rmox_fork:");
    emitf(out, "    mov rax, 57");
    emitf(out, "    syscall");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_reserve:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov rcx, [rel __rmox_task_n]");
    emitf(out, "    cmp rcx, 16");
    emitf(out, "    jae .tresv_fail");
    emitf(out, "    mov rbx, rcx");
    emitf(out, "    mov rax, 293");
    emitf(out, "    lea rdi, [rbp-24]");
    emitf(out, "    xor rsi, rsi");
    emitf(out, "    syscall");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .tresv_fail");
    emitf(out, "    mov eax, [rbp-24]");
    emitf(out, "    mov edx, [rbp-20]");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov qword [rcx+rbx*8], 0");
    emitf(out, "    mov [rcx+128+rbx*8], rax");
    emitf(out, "    mov [rcx+256+rbx*8], rdx");
    emitf(out, "    mov rax, rbx");
    emitf(out, "    inc rbx");
    emitf(out, "    mov [rel __rmox_task_n], rbx");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".tresv_fail:");
    emitf(out, "    mov rax, -1");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_set_pid:");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov [rcx+rdi*8], rsi");
    emitf(out, "    xor rax, rax");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_set_val:");
    emitf(out, "    push rbx");
    emitf(out, "    mov rbx, rsi");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+256+rdi*8]");
    emitf(out, "    push rbx");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rsi, rsp");
    emitf(out, "    mov rdx, 8");
    emitf(out, "    syscall");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    xor rax, rax");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_done:");
    emitf(out, "    mov rcx, [rel __rmox_task_n]");
    emitf(out, "    cmp rcx, 16");
    emitf(out, "    jae .td_fail");
    emitf(out, "    lea rbx, [rel __rmox_tasks]");
    emitf(out, "    mov qword [rbx+rcx*8], 0");
    emitf(out, "    mov [rbx+384+rcx*8], rdi");
    emitf(out, "    mov rax, rcx");
    emitf(out, "    inc rcx");
    emitf(out, "    mov [rel __rmox_task_n], rcx");
    emitf(out, "    ret");
    emitf(out, ".td_fail:");
    emitf(out, "    mov rax, -1");
    emitf(out, "    ret");

    emitf(out, "__rmox_await:");
    emitf(out, "    push rbx");
    emitf(out, "    mov rbx, rdi");
    emitf(out, "    cmp rbx, 0");
    emitf(out, "    jl .aw_fail");
    emitf(out, "    cmp rbx, 15");
    emitf(out, "    ja .aw_fail");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+rbx*8]");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .aw_sync");
    emitf(out, "    mov rax, 61");
    emitf(out, "    xor rsi, rsi");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    xor r10, r10");
    emitf(out, "    syscall");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+128+rbx*8]");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov qword [rsp], 0");
    emitf(out, "    mov rax, 0");
    emitf(out, "    mov rsi, rsp");
    emitf(out, "    mov rdx, 8");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, [rsp]");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");
    emitf(out, ".aw_sync:");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rax, [rcx+384+rbx*8]");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");
    emitf(out, ".aw_fail:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");

    emitf(out, "print:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .print_ret");
    emitf(out, "    mov rsi, rdi");
    emitf(out, "    xor rdx, rdx");
    emitf(out, ".print_len:");
    emitf(out, "    cmp byte [rsi + rdx], 0");
    emitf(out, "    je .print_write");
    emitf(out, "    inc rdx");
    emitf(out, "    jmp .print_len");
    emitf(out, ".print_write:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    syscall");
    emitf(out, ".print_ret:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "input:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 8");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .input_read");
    emitf(out, "    call print");
    emitf(out, ".input_read:");
    emitf(out, "    mov rax, 0");
    emitf(out, "    mov rdi, 0");
    emitf(out, "    lea rsi, [rel __rmox_strbuf]");
    emitf(out, "    mov rdx, 255");
    emitf(out, "    syscall");
    emitf(out, "    cmp rax, 0");
    emitf(out, "    jle .input_empty");
    emitf(out, "    mov rbx, rax");
    emitf(out, "    lea rsi, [rel __rmox_strbuf]");
    emitf(out, "    cmp byte [rsi + rbx - 1], 10");
    emitf(out, "    jne .input_z");
    emitf(out, "    mov byte [rsi + rbx - 1], 0");
    emitf(out, "    dec rbx");
    emitf(out, "    jz .input_z");
    emitf(out, "    cmp byte [rsi + rbx - 1], 13");
    emitf(out, "    jne .input_z");
    emitf(out, "    mov byte [rsi + rbx - 1], 0");
    emitf(out, ".input_z:");
    emitf(out, "    lea rdi, [rel __rmox_strbuf]");
    emitf(out, "    mov byte [rdi + rbx], 0");
    emitf(out, "    lea rax, [rel __rmox_strbuf]");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".input_empty:");
    emitf(out, "    mov byte [rel __rmox_strbuf], 0");
    emitf(out, "    lea rax, [rel __rmox_strbuf]");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "input_int:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    xor rdi, rdi");
    emitf(out, "    call input");
    emitf(out, "    mov rsi, rax");
    emitf(out, "    xor rax, rax");
    emitf(out, "    xor r8, r8");
    emitf(out, "    cmp byte [rsi], 45");
    emitf(out, "    jne .ii_loop");
    emitf(out, "    mov r8, 1");
    emitf(out, "    inc rsi");
    emitf(out, ".ii_loop:");
    emitf(out, "    movzx rcx, byte [rsi]");
    emitf(out, "    test rcx, rcx");
    emitf(out, "    jz .ii_done");
    emitf(out, "    cmp rcx, 48");
    emitf(out, "    jb .ii_done");
    emitf(out, "    cmp rcx, 57");
    emitf(out, "    ja .ii_done");
    emitf(out, "    imul rax, 10");
    emitf(out, "    sub rcx, 48");
    emitf(out, "    add rax, rcx");
    emitf(out, "    inc rsi");
    emitf(out, "    jmp .ii_loop");
    emitf(out, ".ii_done:");
    emitf(out, "    test r8, r8");
    emitf(out, "    jz .ii_ret");
    emitf(out, "    neg rax");
    emitf(out, ".ii_ret:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "rand:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rcx, rdi");
    emitf(out, "    mov rax, [rel __rmox_seed]");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .rand_go");
    emitf(out, "    mov rax, 1234567");
    emitf(out, ".rand_go:");
    emitf(out, "    mov rbx, 1103515245");
    emitf(out, "    imul rax, rbx");
    emitf(out, "    add rax, 12345");
    emitf(out, "    mov [rel __rmox_seed], rax");
    emitf(out, "    test rcx, rcx");
    emitf(out, "    jle .rand_zero");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    div rcx");
    emitf(out, "    mov rax, rdx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".rand_zero:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "print_char:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov [rbp - 1], dil");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    lea rsi, [rbp - 1]");
    emitf(out, "    mov rdx, 1");
    emitf(out, "    syscall");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "print_int:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 40");
    emitf(out, "    mov rax, rdi");
    emitf(out, "    lea rsi, [rbp - 40]");
    emitf(out, "    mov byte [rsi], 0");
    emitf(out, "    mov r8, 0");
    emitf(out, "    test rax, rax");
    emitf(out, "    jns .pi_abs");
    emitf(out, "    mov r8, 1");
    emitf(out, "    neg rax");
    emitf(out, ".pi_abs:");
    emitf(out, "    mov rbx, 10");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .pi_loop");
    emitf(out, "    dec rsi");
    emitf(out, "    mov byte [rsi], '0'");
    emitf(out, "    jmp .pi_sign");
    emitf(out, ".pi_loop:");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    div rbx");
    emitf(out, "    add dl, '0'");
    emitf(out, "    dec rsi");
    emitf(out, "    mov [rsi], dl");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .pi_loop");
    emitf(out, ".pi_sign:");
    emitf(out, "    test r8, r8");
    emitf(out, "    jz .pi_write");
    emitf(out, "    dec rsi");
    emitf(out, "    mov byte [rsi], '-'");
    emitf(out, ".pi_write:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    lea rdx, [rbp - 40]");
    emitf(out, "    sub rdx, rsi");
    emitf(out, "    syscall");
    emitf(out, "    add rsp, 40");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    float_emit_runtime(out);

    for (int i = 0; i < mod->func_count; i++)
        emit_func(out, &mod->funcs[i]);

    emitf(out, "");
    emitf(out, "global _start");
    emitf(out, "_start:");
    emitf(out, "    mov qword [rel __rmox_task_n], 0");
    emitf(out, "    call main");
    emitf(out, "    mov rdi, rax");
    emitf(out, "    mov rax, 60");
    emitf(out, "    syscall");


    {
        int any_gen = 0;
        for (int i = 0; i < mod->func_count; i++)
            if (mod->funcs[i].is_gen) any_gen = 1;
        if (any_gen) {
            emitf(out, "");
            emitf(out, "section .bss");
            for (int i = 0; i < mod->func_count; i++) {
                IrFunc *gf = &mod->funcs[i];
                if (!gf->is_gen) continue;
                int save_bytes = gf->n_vregs * 8;
                if (save_bytes < 8) save_bytes = 8;
                emitf(out, "gen_%s_state: resq 1", gf->name);
                emitf(out, "gen_%s_save: resb %d", gf->name, save_bytes);
            }
        }
    }

    emitf(out, "");
    emitf(out, "section .rodata");
    emitf(out, "__rmox_bounds_msg: db \"array index out of bounds\", 10, 0");
    emitf(out, "__rmox_div0_msg: db \"division by zero\", 10, 0");
    emitf(out, "__rmox_f_nan: db \"nan\", 0");
    emitf(out, "__rmox_f_pinf: db \"inf\", 0");
    emitf(out, "__rmox_f_ninf: db \"-inf\", 0");
    float_emit_rodata(out);


    emitf(out, "section .bss");
    emitf(out, "__rmox_strbuf: resb 256");
    emitf(out, "__rmox_seed: resq 1");
    emitf(out, "__rmox_task_n: resq 1");
    emitf(out, "__rmox_cur_wfd: resq 1");
    emitf(out, "__rmox_tasks: resq 64");
    emitf(out, "section .rodata");
    if (mod->string_count > 0) {
        for (int i = 0; i < mod->string_count; i++) {
            const char *s = mod->strings[i] ? mod->strings[i] : "";

            fprintf(out, "str_%d: db ", i);
            int first = 1;
            for (const char *p = s; *p; ) {
                if (p[0] == '\\' && p[1] == 'n') {
                    if (!first) fprintf(out, ", ");
                    fprintf(out, "10");
                    first = 0;
                    p += 2;
                } else if ((unsigned char)*p < 32 || *p == '"') {
                    if (!first) fprintf(out, ", ");
                    fprintf(out, "%u", (unsigned char)*p);
                    first = 0;
                    p++;
                } else {
                    if (!first) fprintf(out, ", ");
                    fprintf(out, "\"");
                    while (*p && *p != '\\' && (unsigned char)*p >= 32 && *p != '"') {
                        fputc(*p, out);
                        p++;
                    }
                    fprintf(out, "\"");
                    first = 0;
                }
            }
            if (first) fprintf(out, "\"\"");
            fprintf(out, ", 0\n");
        }
    }

    fclose(out);
    c->out = NULL;
    return true;
}

void ir_module_free(IrModule *mod) {
    if (!mod) return;
    for (int i = 0; i < mod->func_count; i++) {
        IrFunc *f = &mod->funcs[i];
        free(f->name);
        free(f->yield_labels);
        for (int j = 0; j < f->inst_count; j++)
            free(f->insts[j].name);
        free(f->insts);
    }
    free(mod->funcs);
    for (int i = 0; i < mod->string_count; i++)
        free(mod->strings[i]);
    free(mod->strings);
    memset(mod, 0, sizeof(*mod));
}


static int ir_fold_binary(IrOp op, int64_t a, int64_t b, int64_t *out) {
    switch (op) {
        case IR_ADD: *out = a + b; return 1;
        case IR_SUB: *out = a - b; return 1;
        case IR_MUL: *out = a * b; return 1;
        case IR_DIV: if (b == 0) return 0; *out = a / b; return 1;
        case IR_MOD: if (b == 0) return 0; *out = a % b; return 1;
        case IR_SHL:
            if (b < 0 || b >= 64) return 0;
            *out = (int64_t)((uint64_t)a << (unsigned)b);
            return 1;
        case IR_SHR:
            if (b < 0 || b >= 64) return 0;
            *out = a >> b;
            return 1;
        case IR_CMPEQ: *out = (a == b); return 1;
        case IR_CMPNE: *out = (a != b); return 1;
        case IR_CMPLT: *out = (a <  b); return 1;
        case IR_CMPLE: *out = (a <= b); return 1;
        case IR_CMPGT: *out = (a >  b); return 1;
        case IR_CMPGE: *out = (a >= b); return 1;
        case IR_AND:   *out = (a && b) ? 1 : 0; return 1;
        case IR_OR:    *out = (a || b) ? 1 : 0; return 1;
        default: return 0;
    }
}

static void ir_copy_to_src(IrInst *in, int src) {
    in->op = IR_COPY;
    in->a = src;
    in->b = -1;
    in->imm = 0;
}

static void ir_to_imm(IrInst *in, int64_t v) {
    in->op = IR_IMM;
    in->imm = v;
    in->a = -1;
    in->b = -1;
}

static int ir_opt_pass(IrFunc *f) {
    if (!f || f->inst_count <= 0) return 0;
    int nv = f->n_vregs;
    if (nv < 1) nv = 1;
    int changed = 0;

    int64_t *kval = (int64_t *)xmalloc(sizeof(int64_t) * (size_t)nv);
    unsigned char *known = (unsigned char *)xmalloc((size_t)nv);
    memset(known, 0, (size_t)nv);

#define KILL_ALL() memset(known, 0, (size_t)nv)
#define KILL(v) do { if ((v) >= 0 && (v) < nv) known[(v)] = 0; } while (0)
#define SET(v, val) do { \
        if ((v) >= 0 && (v) < nv) { kval[(v)] = (int64_t)(val); known[(v)] = 1; } \
    } while (0)
#define IS_KNOWN(v) ((v) >= 0 && (v) < nv && known[(v)])

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];

        switch (in->op) {
            case IR_LABEL:
                KILL_ALL();
                break;

            case IR_CALL:
            case IR_YIELD:
                KILL_ALL();
                break;

            case IR_STORE:
                break;

            case IR_IMM:
                SET(in->dst, in->imm);
                break;

            case IR_COPY:
                if (IS_KNOWN(in->a)) {
                    int64_t v = kval[in->a];
                    ir_to_imm(in, v);
                    SET(in->dst, v);
                    changed = 1;
                } else if (in->dst == in->a) {
                    in->op = IR_NOP;
                    changed = 1;
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_NEG:
                if (IS_KNOWN(in->a)) {
                    ir_to_imm(in, -kval[in->a]);
                    SET(in->dst, in->imm);
                    changed = 1;
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_NOT:
                if (IS_KNOWN(in->a)) {
                    ir_to_imm(in, kval[in->a] ? 0 : 1);
                    SET(in->dst, in->imm);
                    changed = 1;
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR:
            case IR_CMPEQ: case IR_CMPNE:
            case IR_CMPLT: case IR_CMPLE: case IR_CMPGT: case IR_CMPGE:
            case IR_AND: case IR_OR: {
                int ka = IS_KNOWN(in->a);
                int kb = IS_KNOWN(in->b);

                if (ka && kb) {
                    int64_t r;
                    if (ir_fold_binary(in->op, kval[in->a], kval[in->b], &r)) {
                        ir_to_imm(in, r);
                        SET(in->dst, r);
                        changed = 1;
                        break;
                    }
                }


                if (in->a == in->b && in->a >= 0) {
                    if (in->op == IR_SUB || in->op == IR_CMPNE || in->op == IR_CMPLT || in->op == IR_CMPGT) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPEQ || in->op == IR_CMPLE || in->op == IR_CMPGE) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND || in->op == IR_OR) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]);
                        else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                }

                if (kb) {
                    int64_t b = kval[in->b];
                    if ((in->op == IR_ADD || in->op == IR_SUB || in->op == IR_OR) && b == 0) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && (b == 1 || b == -1)) {
                        if (b == 1) {
                            ir_copy_to_src(in, in->a);
                            if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        } else {

                            in->op = IR_NEG;
                            in->b = -1;
                            if (ka) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        }
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && b == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if ((in->op == IR_DIV || in->op == IR_MOD) && b == 1) {
                        if (in->op == IR_DIV) {
                            ir_copy_to_src(in, in->a);
                            if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        } else {
                            ir_to_imm(in, 0);
                            SET(in->dst, 0);
                        }
                        changed = 1;
                        break;
                    }
                    if ((in->op == IR_SHL || in->op == IR_SHR) && b == 0) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && b == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && b != 0) {

                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a] ? 1 : 0); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_OR && b != 0) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPEQ && ka) {
                        ir_to_imm(in, (kval[in->a] == b) ? 1 : 0);
                        SET(in->dst, in->imm);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPNE && ka) {
                        ir_to_imm(in, (kval[in->a] != b) ? 1 : 0);
                        SET(in->dst, in->imm);
                        changed = 1;
                        break;
                    }
                }

                if (ka) {
                    int64_t a = kval[in->a];
                    if ((in->op == IR_ADD || in->op == IR_OR) && a == 0) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == 1) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == -1) {
                        in->op = IR_NEG;
                        in->a = in->b;
                        in->b = -1;
                        if (kb) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && a == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && a != 0) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b] ? 1 : 0); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_OR && a != 0) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_SUB && a == 0) {

                        in->op = IR_NEG;
                        in->a = in->b;
                        in->b = -1;
                        if (kb) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                }

                KILL(in->dst);
                break;
            }

            case IR_JZ:
            case IR_JNZ:
                if (IS_KNOWN(in->a)) {
                    int64_t v = kval[in->a];
                    int take = (in->op == IR_JZ) ? (v == 0) : (v != 0);
                    if (take) {
                        in->op = IR_JMP;
                        in->a = -1;
                    } else {
                        in->op = IR_NOP;
                        in->a = -1;
                        in->imm = 0;
                    }
                    changed = 1;
                }
                break;

            case IR_JMP:

                if (i + 1 < f->inst_count) {
                    IrInst *n = &f->insts[i + 1];
                    if (n->op == IR_LABEL && n->imm == in->imm) {
                        in->op = IR_NOP;
                        changed = 1;
                        break;
                    }
                }

                for (int j = 0; j < f->inst_count; j++) {
                    IrInst *lab = &f->insts[j];
                    if (lab->op != IR_LABEL || lab->imm != in->imm) continue;
                    int k = j + 1;
                    while (k < f->inst_count && f->insts[k].op == IR_NOP) k++;
                    if (k < f->inst_count && f->insts[k].op == IR_JMP &&
                        f->insts[k].imm != in->imm) {
                        in->imm = f->insts[k].imm;
                        changed = 1;
                    }
                    break;
                }
                break;

            case IR_LOAD:
            case IR_LEA_STR:
            case IR_LEA_LOCAL:
            case IR_ARG:
            case IR_RET:
            case IR_COMMENT:
            case IR_NOP:
            default:
                if (in->dst >= 0)
                    KILL(in->dst);
                break;
        }
    }

#undef KILL_ALL
#undef KILL
#undef SET
#undef IS_KNOWN

    free(kval);
    free(known);


    {
        int reachable = 1;
        for (int i = 0; i < f->inst_count; i++) {
            IrInst *in = &f->insts[i];
            if (in->op == IR_LABEL) {
                reachable = 1;
                continue;
            }
            if (!reachable) {
                if (in->op != IR_NOP) {
                    free(in->name);
                    in->name = NULL;
                    in->op = IR_NOP;
                    changed = 1;
                }
                continue;
            }
            if (in->op == IR_JMP || in->op == IR_RET)
                reachable = 0;
        }
    }


    int w = 0;
    for (int r = 0; r < f->inst_count; r++) {
        if (f->insts[r].op == IR_NOP) {
            free(f->insts[r].name);
            f->insts[r].name = NULL;
            continue;
        }
        if (w != r)
            f->insts[w] = f->insts[r];
        w++;
    }
    if (w != f->inst_count) changed = 1;
    f->inst_count = w;

    return changed;
}

static void ir_opt_func(IrFunc *f) {
    if (!f || f->inst_count <= 0) return;
    for (int pass = 0; pass < 8; pass++) {
        if (!ir_opt_pass(f)) break;
    }
}

static void ir_optimize_module(IrModule *mod) {
    if (!mod) return;
    for (int i = 0; i < mod->func_count; i++)
        ir_opt_func(&mod->funcs[i]);
}

bool ir_compile(Compiler *c, AstNode *program, const char *out_path) {
    IrModule mod;
    mod_init(&mod);
    next_label_id = 1;
    locals_clear();
    fields_clear();
    loop_sp = 0;
    float_pool_clear();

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

    bool ok = ir_emit(c, &mod, out_path);
    ir_module_free(&mod);
    return ok;
}
