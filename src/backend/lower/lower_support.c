//lower_support.c

//role: AST expressions to IR instructions.
//emits vregs, calls, string concat, float ops, and array indexing.
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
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
uint32_t float_bits_from_f64(double d) {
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

int local_has(const char *name) {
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
        //reuse last slot rather than killing the whole process mid-lower
        return loc_regs[MAX_IR_LOCALS - 1];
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
static int int_width_bits(const Type *t) {
    if (!t) return 64;
    if (t->kind == TYPE_CHAR || t->kind == TYPE_BOOL) return 8;
    if (t->kind == TYPE_INT) return t->width > 0 ? t->width : 64;
    return 64;
}

static int is_int_like(const Type *t) {
    return t && (t->kind == TYPE_INT || t->kind == TYPE_CHAR || t->kind == TYPE_BOOL ||
                 t->kind == TYPE_ENUM);
}

//fit v into integer type *to: mask for unsigned, sign-extend for signed narrow
static int trunc_int(IrFunc *f, int v, const Type *to) {
    if (!to || !is_int_like(to)) return v;
    int w = int_width_bits(to);
    if (w >= 64) {
        //u64 stays full register; no mask needed
        return v;
    }
    int mask = new_vreg(f), r = new_vreg(f);
    int64_t m = (w == 8) ? 0xff : (w == 16) ? 0xffff : 0xffffffff;
    func_emit(f, IR_IMM, mask, -1, -1, m, NULL);
    func_emit(f, IR_BAND, r, v, mask, 0, NULL);
    if (to->kind == TYPE_INT && !to->is_unsigned) {
        //sign-extend: (x << (64-w)) >> (64-w) arithmetic
        int sh = new_vreg(f), t1 = new_vreg(f), t2 = new_vreg(f);
        func_emit(f, IR_IMM, sh, -1, -1, 64 - w, NULL);
        func_emit(f, IR_SHL, t1, r, sh, 0, NULL);
        func_emit(f, IR_SHR, t2, t1, sh, 0, NULL); //SAR via IR_SHR in codegen
        return t2;
    }
    return r;
}

int coerce_value(IrFunc *f, int v, const Type *to, const Type *from) {
    if (!to || to->kind == TYPE_VOID) return v;
    //integer width / signedness fit even when both are int-like
    if (is_int_like(to) && is_int_like(from)) {
        int tw = int_width_bits(to);
        int fw = int_width_bits(from);
        int tu = (to->kind == TYPE_INT) ? to->is_unsigned : 0;
        int fu = (from->kind == TYPE_INT) ? from->is_unsigned : 0;
        if (tw != fw || tu != fu || tw < 64)
            return trunc_int(f, v, to);
        return v;
    }
    if (!from || is_float_type(to) == is_float_type(from))
        return v;
    //int -> float: for unsigned source mark via imm=1 on IR_I2F later path
    if (is_float_type(to) && is_int_like(from)) {
        int t = new_vreg(f);
        int u = (from->kind == TYPE_INT && from->is_unsigned) ? 1 : 0;
        func_emit(f, IR_I2F, t, v, -1, u, NULL);
        return t;
    }
    if (is_int_like(to) && is_float_type(from)) {
        int t = new_vreg(f);
        func_emit(f, IR_F2I, t, v, -1, 0, NULL);
        return trunc_int(f, t, to);
    }
    return v;
}

int ptr_offset(IrFunc *f, int ptr, int bytes) {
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
AstNode *struct_pointer_of(AstNode *obj) {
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
int checked_elem_addr(IrFunc *f, int base, int idx, int len) {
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

int array_len_behind_ptr(const Type *t) {
    return (t && t->kind == TYPE_PTR && t->base && t->base->kind == TYPE_ARRAY)
        ? t->base->array_size : 0;
}

//address of an lvalue, or -1 if it cannot be taken
int lower_addr(Compiler *c, IrModule *m, IrFunc *f, AstNode *n) {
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
