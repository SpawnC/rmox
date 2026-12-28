//lower_expr.c

//role: AST expressions to IR instructions.
//emits vregs, calls, string concat, float ops, and array indexing.
#include "../compiler.h"
#include "../ir.h"
#include "priv.h"
void ptr_targets_clear(void);
void ptr_target_bind(int vreg, const char *name);
const char *ptr_target_lookup(int vreg);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <ctype.h>

//ieee754 single bits from double literal (f32 view)
static uint32_t float_bits_from_f64(double d) {
    float f = (float)d;
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
}


int next_label_id = 1;
char *rf_names[256];
int rf_nfields[256];
int rf_n;
void rf_register(const char *name, int nf) {
    if (!name || rf_n >= 256) return;
    for (int i = 0; i < rf_n; i++)
        if (rf_names[i] && strcmp(rf_names[i], name) == 0) {
            rf_nfields[i] = nf;
            return;
        }
    rf_names[rf_n] = strndup_own(name, strlen(name));
    rf_nfields[rf_n++] = nf;
}
int rf_lookup(const char *name) {
    if (!name) return 0;
    for (int i = 0; i < rf_n; i++)
        if (rf_names[i] && strcmp(rf_names[i], name) == 0)
            return rf_nfields[i];
    return 0;
}

int new_label(void) { return next_label_id++; }


char *loc_names[MAX_IR_LOCALS];
int loc_regs[MAX_IR_LOCALS];
int loc_count;

void locals_clear(void) {
    for (int i = 0; i < loc_count; i++) {
        free(loc_names[i]);
        loc_names[i] = NULL;
    }
    loc_count = 0;
}

static int local_has(const char *name) {
    if (!name) return 0;
    for (int i = 0; i < loc_count; i++) {
        if (loc_names[i] && strcmp(loc_names[i], name) == 0)
            return 1;
    }
    return 0;
}

int local_get(IrFunc *f, const char *name) {
    for (int i = 0; i < loc_count; i++) {
        if (loc_names[i] && strcmp(loc_names[i], name) == 0)
            return loc_regs[i];
    }
    if (loc_count >= MAX_IR_LOCALS) {
        fprintf(stderr, "rmoxc: error: too many locals in function (max %d)\n", MAX_IR_LOCALS);
        exit(1);
    }
    int r = new_vreg(f);
    loc_names[loc_count] = strndup_own(name, strlen(name));
    loc_regs[loc_count] = r;
    loc_count++;
    return r;
}


char *arr_names[MAX_IR_ARRAYS];
int arr_base[MAX_IR_ARRAYS];
int arr_len[MAX_IR_ARRAYS];
int arr_count;

void arrays_clear(void) {
    for (int i = 0; i < arr_count; i++) {
        free(arr_names[i]);
        arr_names[i] = NULL;
    }
    arr_count = 0;
}

int array_find(const char *name, int *base_out, int *len_out) {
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

void array_bind(IrFunc *f, const char *name, int n) {
    if (!f || !name || n <= 0 || n > 4096) return;
    if (arr_count >= MAX_IR_ARRAYS) {
        fprintf(stderr, "rmoxc: error: too many arrays in function (max %d)\n", MAX_IR_ARRAYS);
        exit(1);
    }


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


char *fld_keys[MAX_IR_FIELDS];
int fld_regs[MAX_IR_FIELDS];
int fld_count;

void fields_clear(void) {
    for (int i = 0; i < fld_count; i++) {
        free(fld_keys[i]);
        fld_keys[i] = NULL;
    }
    fld_count = 0;
    ptr_targets_clear();
}

void field_bind(const char *var, const char *field, int reg) {
    if (fld_count >= MAX_IR_FIELDS) return;
    char key[128];
    snprintf(key, sizeof key, "%s.%s", var, field);
    fld_keys[fld_count] = strndup_own(key, strlen(key));
    fld_regs[fld_count] = reg;
    fld_count++;
}

int var_field_count(const char *var) {
    int n = 0;
    if (!var) return 0;
    size_t vl = strlen(var);
    for (int i = 0; i < fld_count; i++) {
        if (fld_keys[i] && strncmp(fld_keys[i], var, vl) == 0 && fld_keys[i][vl] == '.') n++;
    }
    return n;
}
int field_lookup(const char *var, const char *field) {
    char key[128];
    snprintf(key, sizeof key, "%s.%s", var, field);
    for (int i = 0; i < fld_count; i++) {
        if (fld_keys[i] && strcmp(fld_keys[i], key) == 0)
            return fld_regs[i];
    }
    return -1;
}

//track which named local a pointer vreg was derived from (&p)

#define MAX_PTR_TGTS 128
static int ptr_tgt_vreg[MAX_PTR_TGTS];
static char *ptr_tgt_name[MAX_PTR_TGTS];
static int ptr_tgt_n;

void ptr_target_bind(int vreg, const char *name) {
    if (!name || ptr_tgt_n >= MAX_PTR_TGTS) return;
    for (int i = 0; i < ptr_tgt_n; i++) {
        if (ptr_tgt_vreg[i] == vreg) {
            ptr_tgt_name[i] = strndup_own(name, strlen(name));
            return;
        }
    }
    ptr_tgt_vreg[ptr_tgt_n] = vreg;
    ptr_tgt_name[ptr_tgt_n] = strndup_own(name, strlen(name));
    ptr_tgt_n++;
}

const char *ptr_target_lookup(int vreg) {
    for (int i = 0; i < ptr_tgt_n; i++)
        if (ptr_tgt_vreg[i] == vreg) return ptr_tgt_name[i];
    return NULL;
}

void ptr_targets_clear(void) {
    for (int i = 0; i < ptr_tgt_n; i++)
        ptr_tgt_name[i] = NULL;
    ptr_tgt_n = 0;
}


char *tl_names[MAX_TYPE_LAYOUTS];
char *tl_fields[MAX_TYPE_LAYOUTS][MAX_TYPE_FIELDS];
int tl_nfields[MAX_TYPE_LAYOUTS];
int tl_count;

void type_layout_add(const char *type_name, char **fields, int nfields) {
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

int type_layout_find(const char *type_name) {
    if (!type_name) return -1;
    for (int i = 0; i < tl_count; i++) {
        if (tl_names[i] && strcmp(tl_names[i], type_name) == 0)
            return i;
    }
    return -1;
}


void ensure_struct_fields(IrFunc *f, const char *var, const char *type_name) {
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
    int n = tl_nfields[ti];
    if (n <= 0 || field_lookup(var, tl_fields[ti][0]) >= 0) return;
    int first = new_vreg(f);
    for (int i = 1; i < n; i++)
        (void)new_vreg(f);
    for (int i = 0; i < n; i++) {
        int fr = first + n - 1 - i;
        field_bind(var, tl_fields[ti][i], fr);
        func_emit(f, IR_IMM, fr, -1, -1, 0, NULL);
    }
}

int is_float_type(const Type *t) {
    return t && (t->kind == TYPE_FLOAT || t->kind == TYPE_DOUBLE);
}

//implicit int <-> float conversion at assignment-like boundaries
int coerce_value(IrFunc *f, int v, const Type *to, const Type *from) {
    if (!to || !from || to->kind == TYPE_VOID || is_float_type(to) == is_float_type(from))
        return v;
    int t = new_vreg(f);
    func_emit(f, is_float_type(to) ? IR_I2F : IR_F2I, t, v, -1, 0, NULL);
    return t;
}

static int ptr_offset(IrFunc *f, int ptr, int bytes) {
    int k = new_vreg(f), r = new_vreg(f);
    func_emit(f, IR_IMM, k, -1, -1, bytes, NULL);
    func_emit(f, IR_ADD, r, ptr, k, 0, NULL);
    return r;
}

void load_struct_fields(IrFunc *f, int ptr, int n, int *out) {
    for (int i = 0; i < n; i++) {
        int addr = ptr_offset(f, ptr, i * 8);
        out[i] = new_vreg(f);
        func_emit(f, IR_LOAD, out[i], addr, 0, 0, NULL);
    }
}

//the pointer expression behind p^, *p, or a ptr[Struct] used as p.field
static AstNode *struct_pointer_of(AstNode *obj) {
    if (!obj) return NULL;
    if (obj->kind == AST_DEREF) return obj->as.access.object;
    if (obj->kind == AST_UNARY && obj->as.binary.op == TOK_STAR)
        return obj->as.binary.right ? obj->as.binary.right : obj->as.binary.left;
    if (obj->type && obj->type->kind == TYPE_PTR && obj->type->base &&
        obj->type->base->kind == TYPE_STRUCT)
        return obj;
    return NULL;
}

//base + index*8 with a runtime check 0 <= index < len
static int checked_elem_addr(IrFunc *f, int base, int idx, int len) {
    if (len > 0) {
        int z = new_vreg(f), n = new_vreg(f), lo = new_vreg(f), hi = new_vreg(f);
        int bad = new_label(), ok = new_label();
        func_emit(f, IR_IMM, z, -1, -1, 0, NULL);
        func_emit(f, IR_IMM, n, -1, -1, len, NULL);
        func_emit(f, IR_CMPGE, lo, idx, z, 0, NULL);
        func_emit(f, IR_JZ, -1, lo, -1, bad, NULL);
        func_emit(f, IR_CMPLT, hi, idx, n, 0, NULL);
        func_emit(f, IR_JNZ, -1, hi, -1, ok, NULL);
        func_emit(f, IR_LABEL, -1, -1, -1, bad, NULL);
        func_emit(f, IR_CALL, -1, -1, -1, 0, "__rmox_bounds");
        func_emit(f, IR_LABEL, -1, -1, -1, ok, NULL);
    }
    int eight = new_vreg(f), off = new_vreg(f), addr = new_vreg(f);
    func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
    func_emit(f, IR_MUL, off, idx, eight, 0, NULL);
    func_emit(f, IR_ADD, addr, base, off, 0, NULL);
    return addr;
}

static int array_len_behind_ptr(const Type *t) {
    return (t && t->kind == TYPE_PTR && t->base && t->base->kind == TYPE_ARRAY)
        ? t->base->array_size : 0;
}

//address of an lvalue, or -1 if it cannot be taken
static int lower_addr(Compiler *c, IrModule *m, IrFunc *f, AstNode *n) {
    if (!n) return -1;
    if (n->kind == AST_IDENT && n->as.name) {
        int lv = -1, len = 0;
        if (!array_find(n->as.name, &lv, &len)) {
            if (n->type && n->type->kind == TYPE_STRUCT && n->type->name &&
                type_layout_find(n->type->name) >= 0) {
                int ti = type_layout_find(n->type->name);
                ensure_struct_fields(f, n->as.name, n->type->name);
                lv = field_lookup(n->as.name, tl_fields[ti][0]);
            } else {
                lv = local_get(f, n->as.name);
            }
        }
        int r = new_vreg(f);
        func_emit(f, IR_LEA_LOCAL, r, lv, -1, 0, NULL);
        return r;
    }
    if (n->kind == AST_INDEX) {
        AstNode *obj = n->as.access.object;
        int base = -1, len = 0, ab, al;
        if (obj && obj->kind == AST_IDENT && array_find(obj->as.name, &ab, &al)) {
            base = lower_addr(c, m, f, obj);
            len = al;
        } else if (obj && obj->type && obj->type->kind == TYPE_PTR) {
            base = lower_expr(c, m, f, obj);
            len = array_len_behind_ptr(obj->type);
        } else {
            return -1;
        }
        return checked_elem_addr(f, base, lower_expr(c, m, f, n->as.access.index), len);
    }
    if (n->kind == AST_MEMBER) {
        AstNode *obj = n->as.access.object;
        AstNode *p = struct_pointer_of(obj);
        if (p && n->as.access.field_index >= 0)
            return ptr_offset(f, lower_expr(c, m, f, p), n->as.access.field_index * 8);
        if (obj && obj->kind == AST_IDENT && obj->type && obj->type->kind == TYPE_STRUCT &&
            obj->type->name) {
            ensure_struct_fields(f, obj->as.name, obj->type->name);
            int fr = field_lookup(obj->as.name, n->as.access.member);
            if (fr < 0) return -1;
            int r = new_vreg(f);
            func_emit(f, IR_LEA_LOCAL, r, fr, -1, 0, NULL);
            return r;
        }
        return -1;
    }
    if (n->kind == AST_DEREF)
        return lower_expr(c, m, f, n->as.access.object);
    if (n->kind == AST_UNARY && n->as.binary.op == TOK_STAR)
        return lower_expr(c, m, f, n->as.binary.right ? n->as.binary.right : n->as.binary.left);
    return -1;
}


char *enum_const_names[MAX_ENUM_CONSTS];
int64_t enum_const_vals[MAX_ENUM_CONSTS];
int enum_const_count;

void enum_const_add(const char *name, int64_t val) {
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

int enum_const_find(const char *name, int64_t *out) {
    if (!name) return 0;
    for (int i = 0; i < enum_const_count; i++) {
        if (enum_const_names[i] && strcmp(enum_const_names[i], name) == 0) {
            if (out) *out = enum_const_vals[i];
            return 1;
        }
    }
    return 0;
}


int loop_cont[MAX_IR_LOOPS];
int loop_brk[MAX_IR_LOOPS];
int loop_sp;


AstNode *defer_nodes[MAX_IR_DEFER];
int defer_n;


int lower_expr(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);
void lower_stmt(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);

void lower_defers_from(Compiler *c, IrModule *m, IrFunc *f, int from) {
    for (int i = defer_n - 1; i >= from; i--) {
        if (defer_nodes[i])
            lower_stmt(c, m, f, defer_nodes[i]);
    }
}


int const_eval(AstNode *node, int64_t *out) {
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
        case AST_BINARY: {
            TokenType op = node->as.binary.op;

            if (op == TOK_AND) {
                //value is always 0 or 1

                int dst = new_vreg(f);
                int falsy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_JZ, -1, L, -1, falsy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                int one = new_vreg(f);
                func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                //dst = R != 0 ? 1 : 0

                {
                    int z = new_label();
                    int e2 = new_label();
                    func_emit(f, IR_JZ, -1, R, -1, z, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                    func_emit(f, IR_JMP, -1, -1, -1, e2, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, z, NULL);
                    func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, e2, NULL);
                }
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, falsy, NULL);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }
            if (op == TOK_OR) {
                //value is always 0 or 1

                int dst = new_vreg(f);
                int truthy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_JNZ, -1, L, -1, truthy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                {
                    int z = new_label();
                    int e2 = new_label();
                    int one = new_vreg(f);
                    func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                    func_emit(f, IR_JZ, -1, R, -1, z, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                    func_emit(f, IR_JMP, -1, -1, -1, e2, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, z, NULL);
                    func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, e2, NULL);
                }
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, truthy, NULL);
                {
                    int one = new_vreg(f);
                    func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                }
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
                        else if (a == INT64_MIN && b == -1) r = INT64_MIN;
                        else r = a / b;
                        break;
                    case TOK_PERCENT:
                        if (b == 0) ok = 0;
                        else if (a == INT64_MIN && b == -1) r = 0;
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
                        //float arithmetic / compare
            {
                Type *lt = node->as.binary.left ? node->as.binary.left->type : NULL;
                Type *rt = node->as.binary.right ? node->as.binary.right->type : NULL;
                Type *nt = node->type;
                int lf = lt && (lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE);
                int rf = rt && (rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE);
                int nf = nt && (nt->kind == TYPE_FLOAT || nt->kind == TYPE_DOUBLE ||
                               nt->kind == TYPE_BOOL);
                if (lf || rf || (nf && (lf || rf))) {
                                        //const fold float op float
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
                        //string compare by contents, not pointers
            {
            Type *slt = node->as.binary.left ? node->as.binary.left->type : NULL;
            Type *srt = node->as.binary.right ? node->as.binary.right->type : NULL;
            if (op == TOK_PLUS &&
                slt && srt && slt->kind == TYPE_STRING && srt->kind == TYPE_STRING) {
                int L = lower_expr(c, m, f, node->as.binary.left);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_ARG, -1, L, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, R, -1, 1, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
                return dst;
            }
            if ((op == TOK_EQEQ || op == TOK_NEQ) &&
                slt && srt && slt->kind == TYPE_STRING && srt->kind == TYPE_STRING) {
                int L = lower_expr(c, m, f, node->as.binary.left);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_ARG, -1, L, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, R, -1, 1, NULL);
                int cmp = new_vreg(f);
                func_emit(f, IR_CALL, cmp, -1, -1, 2, "strcmp");
                int dst = new_vreg(f);
                int zero = new_vreg(f);
                func_emit(f, IR_IMM, zero, -1, -1, 0, NULL);
                func_emit(f, op == TOK_EQEQ ? IR_CMPEQ : IR_CMPNE, dst, cmp, zero, 0, NULL);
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
                case TOK_AND:   iop = IR_AND; break;
                case TOK_OR:    iop = IR_OR; break;
                case TOK_AMP:   iop = IR_BAND; break;
                case TOK_PIPE:  iop = IR_BOR; break;
                case TOK_CARET: case TOK_CARET_BIT: iop = IR_BXOR; break;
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
                v = coerce_value(f, v, &want, node->as.call.args[0]->type);
                func_emit(f, IR_ARG, -1, v, -1, 0, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 1, fname);
                return dst;
            }

            //clamp(x, lo, hi) -> min(max(x, lo), hi)
            if (fname && strcmp(bname, "clamp") == 0 && node->as.call.arg_count == 3) {
                int x = lower_expr(c, m, f, node->as.call.args[0]);
                int lo = lower_expr(c, m, f, node->as.call.args[1]);
                int hi = lower_expr(c, m, f, node->as.call.args[2]);
                int t1 = new_vreg(f);
                func_emit(f, IR_CMPGT, t1, x, lo, 0, NULL);
                int mx = new_vreg(f);
                //select: if x>lo then x else lo  -> use branches via IR
                //simpler: max(x,lo) then min with hi via sequential compares in arithmetic form
                //max: (a>b)?a:b
                {
                    int a = x, b = lo;
                    int gt = new_vreg(f);
                    func_emit(f, IR_CMPGT, gt, a, b, 0, NULL);
                    int lab_t = new_vreg(f); // misuse - use labels via IR_LABEL not available easily
                    //emit max as: dst = a; if a < b dst = b
                    int dst1 = new_vreg(f);
                    func_emit(f, IR_COPY, dst1, a, -1, 0, NULL);
                    int lt = new_vreg(f);
                    func_emit(f, IR_CMPLT, lt, a, b, 0, NULL);
                    //cannot branch easily without stmt lower - use call min/max if exist
                    (void)lt; (void)dst1; (void)gt;
                }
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
            int val = lower_expr(c, m, f, node->as.assign.value);
            AstNode *tgt = node->as.assign.target;
            Type *tt = tgt ? tgt->type : NULL;
            Type *vt = node->as.assign.value ? node->as.assign.value->type : NULL;
            TokenType aop = node->as.assign.op;
            if (aop != TOK_EQ && tgt) {
                //load current value, apply the operator, then do a plain store
                int cur = lower_expr(c, m, f, tgt);
                int dst = new_vreg(f);
                if (aop == TOK_PLUS_EQ && tt && tt->kind == TYPE_STRING) {
                    func_emit(f, IR_ARG, -1, cur, -1, 0, NULL);
                    func_emit(f, IR_ARG, -1, val, -1, 1, NULL);
                    func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
                } else {
                    int uf = is_float_type(tt) || is_float_type(vt);
                    if (uf) {
                        Type ft = {0};
                        ft.kind = TYPE_FLOAT;
                        cur = coerce_value(f, cur, &ft, tt);
                        val = coerce_value(f, val, &ft, vt);
                        vt = &ft;
                        dst = new_vreg(f);
                    }
                    IrOp iop = uf ? IR_FADD : IR_ADD;
                    if (aop == TOK_MINUS_EQ) iop = uf ? IR_FSUB : IR_SUB;
                    else if (aop == TOK_STAR_EQ) iop = uf ? IR_FMUL : IR_MUL;
                    else if (aop == TOK_SLASH_EQ) iop = uf ? IR_FDIV : IR_DIV;
                    else if (aop == TOK_PERCENT_EQ) iop = IR_MOD;
                    else if (aop == TOK_LSHIFT_EQ) iop = IR_SHL;
                    else if (aop == TOK_RSHIFT_EQ) iop = IR_SHR;
                    else if (aop == TOK_AMP_EQ) iop = IR_BAND;
                    else if (aop == TOK_PIPE_EQ) iop = IR_BOR;
                    else if (aop == TOK_CARET_EQ) iop = IR_BXOR;
                    func_emit(f, iop, dst, cur, val, 0, NULL);
                }
                val = dst;
            }
            val = coerce_value(f, val, tt, vt);
            if (tgt && tgt->kind == AST_IDENT) {
                TokenType op = TOK_EQ;
                //struct copy: p = q or p = {..}

                if (op == TOK_EQ) {
                    const char *tn = NULL;
                    if (tt && tt->kind == TYPE_STRUCT && tt->name) tn = tt->name;
                    int ti = tn ? type_layout_find(tn) : -1;
                    if (ti >= 0 && tl_nfields[ti] > 0) {
                        ensure_struct_fields(f, tgt->as.name, tn);
                        AstNode *rhs = node->as.assign.value;
                        if (rhs && rhs->kind == AST_IDENT && rhs->as.name) {
                            ensure_struct_fields(f, rhs->as.name, tn);
                            for (int i = 0; i < tl_nfields[ti]; i++) {
                                int dstf = field_lookup(tgt->as.name, tl_fields[ti][i]);
                                int srcf = field_lookup(rhs->as.name, tl_fields[ti][i]);
                                if (dstf >= 0 && srcf >= 0)
                                    func_emit(f, IR_COPY, dstf, srcf, -1, 0, NULL);
                            }
                            return field_lookup(tgt->as.name, tl_fields[ti][0]);
                        }
                        if (rhs && rhs->kind == AST_STRUCT_LIT) {
                            for (int i = 0; i < tl_nfields[ti]; i++) {
                                int dstf = field_lookup(tgt->as.name, tl_fields[ti][i]);
                                if (dstf < 0) continue;
                                if (i < rhs->as.block.stmt_count && rhs->as.block.stmts[i]) {
                                    int v = lower_expr(c, m, f, rhs->as.block.stmts[i]);
                                    func_emit(f, IR_COPY, dstf, v, -1, 0, NULL);
                                } else {
                                    func_emit(f, IR_IMM, dstf, -1, -1, 0, NULL);
                                }
                            }
                            return field_lookup(tgt->as.name, tl_fields[ti][0]);
                        }
                        //call result already lowered to val - only first field; try sret

                        if (rhs && rhs->kind == AST_CALL) {
                            //val is field 0 of the call just made; fetch the rest
                            func_emit(f, IR_COPY, field_lookup(tgt->as.name, tl_fields[ti][0]), val, -1, 0, NULL);
                            if (tl_nfields[ti] > 1)
                                func_emit(f, IR_COMMENT, field_lookup(tgt->as.name, tl_fields[ti][1]),
                                          -1, -1, 1, "__capture_rdx");
                            for (int i = 2; i < tl_nfields[ti]; i++)
                                func_emit(f, IR_COMMENT, field_lookup(tgt->as.name, tl_fields[ti][i]),
                                          -1, -1, i, "__load_sret");
                            return val;
                        }
                    }
                }
                int lr = local_get(f, tgt->as.name);
                if (op != TOK_EQ) {
                    int cur = lr;
                    //managed strings: s += t
                    if (op == TOK_PLUS_EQ && tt && tt->kind == TYPE_STRING) {
                        func_emit(f, IR_ARG, -1, cur, -1, 0, NULL);
                        func_emit(f, IR_ARG, -1, val, -1, 1, NULL);
                        int dst = new_vreg(f);
                        func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
                        func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
                        return lr;
                    }
                    int dst = new_vreg(f);
                    int use_f = tt && (tt->kind == TYPE_FLOAT || tt->kind == TYPE_DOUBLE);
                    IrOp iop = use_f ? IR_FADD : IR_ADD;
                    if (op == TOK_MINUS_EQ) iop = use_f ? IR_FSUB : IR_SUB;
                    else if (op == TOK_STAR_EQ) iop = use_f ? IR_FMUL : IR_MUL;
                    else if (op == TOK_SLASH_EQ) iop = use_f ? IR_FDIV : IR_DIV;
                    else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
                    else if (op == TOK_LSHIFT_EQ) iop = IR_SHL;
                    else if (op == TOK_RSHIFT_EQ) iop = IR_SHR;
                    else if (op == TOK_AMP_EQ) iop = IR_BAND;
                    else if (op == TOK_PIPE_EQ) iop = IR_BOR;
                    else if (op == TOK_CARET_EQ) iop = IR_BXOR;
                    func_emit(f, iop, dst, cur, val, 0, NULL);
                    func_emit(f, IR_COPY, lr, dst, -1, 0, NULL);
                    return lr;
                }
                func_emit(f, IR_COPY, lr, val, -1, 0, NULL);
                {
                    const char *pt = ptr_target_lookup(val);
                    if (pt) ptr_target_bind(lr, pt);
                }
                return lr;
            }

            if (tgt && (tgt->kind == AST_DEREF ||
                        (tgt->kind == AST_UNARY && tgt->as.binary.op == TOK_STAR))) {
                AstNode *pnode = (tgt->kind == AST_DEREF)
                    ? tgt->as.access.object
                    : (tgt->as.binary.left ? tgt->as.binary.left : tgt->as.binary.right);
                int ptr = lower_expr(c, m, f, pnode);
                Type *st = tgt->type;
                AstNode *rhs = node->as.assign.value;
                int ti = (st && st->kind == TYPE_STRUCT && st->name) ? type_layout_find(st->name) : -1;
                if (ti >= 0 && rhs) {
                    int src[MAX_TYPE_FIELDS];
                    int nf = tl_nfields[ti];
                    if (rhs->kind == AST_IDENT) {
                        ensure_struct_fields(f, rhs->as.name, st->name);
                        for (int k = 0; k < nf; k++)
                            src[k] = field_lookup(rhs->as.name, tl_fields[ti][k]);
                    } else if (rhs->kind == AST_STRUCT_LIT) {
                        for (int k = 0; k < nf; k++)
                            src[k] = lower_expr(c, m, f, k < rhs->as.block.stmt_count ? rhs->as.block.stmts[k] : NULL);
                    } else {
                        diag_error(c, node, "r3", "this struct assignment through a pointer is not supported yet");
                        return val;
                    }
                    for (int k = 0; k < nf; k++)
                        func_emit(f, IR_STORE, -1, ptr_offset(f, ptr, k * 8), src[k], 0, strndup_own("ptr", 3));
                    return val;
                }
                func_emit(f, IR_STORE, -1, ptr, val, 0, strndup_own("ptr", 3));
                return val;
            }

            if (tgt && tgt->kind == AST_INDEX &&
                !(tgt->as.access.object && tgt->as.access.object->kind == AST_IDENT &&
                  array_find(tgt->as.access.object->as.name, NULL, NULL))) {
                int ptr = lower_expr(c, m, f, tgt->as.access.object);
                int idxv = lower_expr(c, m, f, tgt->as.access.index);
                int known_len = array_len_behind_ptr(tgt->as.access.object->type);
                if (known_len > 0)
                    (void)checked_elem_addr(f, ptr, idxv, known_len);
                Type *ot = tgt->as.access.object ? tgt->as.access.object->type : NULL;
                int scale = 8;
                if (ot && (ot->kind == TYPE_STRING || ot->kind == TYPE_CHAR))
                    scale = 1;
                else if (ot && ot->kind == TYPE_PTR && ot->base &&
                         (ot->base->kind == TYPE_CHAR || ot->base->kind == TYPE_STRING))
                    scale = 1;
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
                func_emit(f, IR_IMM, sc, -1, -1, scale, NULL);
                func_emit(f, IR_MUL, off, idxv, sc, 0, NULL);
                func_emit(f, IR_ADD, addr, ptr, off, 0, NULL);
                func_emit(f, IR_STORE, -1, addr, val, 0, strndup_own("ptr", 3));
                return val;
            }
            //a[i].field = val

            if (tgt && tgt->kind == AST_MEMBER &&
                tgt->as.access.object && tgt->as.access.object->kind == AST_INDEX &&
                tgt->as.access.member &&
                tgt->as.access.object->as.access.object &&
                tgt->as.access.object->as.access.object->kind == AST_IDENT &&
                tgt->as.access.object->as.access.index &&
                tgt->as.access.object->as.access.index->kind == AST_INT_LIT) {
                const char *an = tgt->as.access.object->as.access.object->as.name;
                long long idx = tgt->as.access.object->as.access.index->as.int_val;
                char vname[96];
                snprintf(vname, sizeof vname, "%s[%lld]", an, idx);
                int fr = field_lookup(vname, tgt->as.access.member);
                if (fr < 0) {
                    fr = new_vreg(f);
                    field_bind(vname, tgt->as.access.member, fr);
                }
                func_emit(f, IR_COPY, fr, val, -1, 0, NULL);
                return fr;
            }
            if (tgt && tgt->kind == AST_MEMBER && struct_pointer_of(tgt->as.access.object) &&
                tgt->as.access.field_index >= 0) {
                func_emit(f, IR_STORE, -1, lower_addr(c, m, f, tgt), val, 0, strndup_own("ptr", 3));
                return val;
            }
            //obj.inner.field = val
            if (tgt && tgt->kind == AST_MEMBER && tgt->as.access.object &&
                tgt->as.access.object->kind == AST_MEMBER) {
                AstNode *in = tgt->as.access.object;
                int fr = -1;
                if (in->as.access.object && in->as.access.object->kind == AST_IDENT) {
                    char key[128];
                    snprintf(key, sizeof key, "%s.%s", in->as.access.member, tgt->as.access.member);
                    fr = field_lookup(in->as.access.object->as.name, key);
                }
                if (fr < 0)
                    diag_error(c, node, "r3", "assignment to this nested field is not supported yet");
                else
                    func_emit(f, IR_COPY, fr, val, -1, 0, NULL);
                return val;
            }
            if (tgt && tgt->kind == AST_MEMBER && tgt->as.access.object &&
                tgt->as.access.object->kind == AST_INDEX && tgt->as.access.object->as.access.index &&
                tgt->as.access.object->as.access.index->kind != AST_INT_LIT) {
                diag_error(c, node, "r3", "variable index into an array of structs is not supported yet");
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
                TokenType op = TOK_EQ;
                if (op != TOK_EQ) {
                    int dst = new_vreg(f);
                    IrOp iop = IR_ADD;
                    if (op == TOK_MINUS_EQ) iop = IR_SUB;
                    else if (op == TOK_STAR_EQ) iop = IR_MUL;
                    else if (op == TOK_SLASH_EQ) iop = IR_DIV;
                    else if (op == TOK_PERCENT_EQ) iop = IR_MOD;
                    else if (op == TOK_LSHIFT_EQ) iop = IR_SHL;
                    else if (op == TOK_RSHIFT_EQ) iop = IR_SHR;
                    else if (op == TOK_AMP_EQ) iop = IR_BAND;
                    else if (op == TOK_PIPE_EQ) iop = IR_BOR;
                    else if (op == TOK_CARET_EQ) iop = IR_BXOR;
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
                                        //sTORE with name=alen string, imm=base -> bounds in emit
                    char alen_buf[32];
                    snprintf(alen_buf, sizeof alen_buf, "%d", alen);
                    func_emit(f, IR_STORE, -1, idxv, val, base, strndup_own(alen_buf, strlen(alen_buf)));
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
