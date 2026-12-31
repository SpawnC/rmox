//priv.h
#ifndef RMOX_BACKEND_PRIV_H
#define RMOX_BACKEND_PRIV_H

#include "../compiler.h"
#include "../ir.h"

enum { MAX_IR_LOCALS = 128, MAX_IR_ARRAYS = 32, MAX_IR_FIELDS = 128,
       MAX_TYPE_LAYOUTS = 32, MAX_TYPE_FIELDS = 16, MAX_ENUM_CONSTS = 128,
       MAX_IR_LOOPS = 32, MAX_IR_DEFER = 32 };

void mod_init(IrModule *m);
int  mod_string(IrModule *m, const char *s);
IrFunc *mod_add_func(IrModule *m, const char *name);
void func_emit(IrFunc *f, IrOp op, int dst, int a, int b, int64_t imm, const char *name);
int  new_vreg(IrFunc *f);
int  new_label(void);
void rf_register(const char *name, int nf);
int  rf_lookup(const char *name);

void locals_clear(void);
int  local_get(IrFunc *f, const char *name);
void arrays_clear(void);
int  array_find(const char *name, int *base_out, int *len_out);
void array_bind(IrFunc *f, const char *name, int n);
void fields_clear(void);
void field_bind(const char *var, const char *field, int reg);
int  var_field_count(const char *var);
int  field_lookup(const char *var, const char *field);
int  is_float_type(const Type *t);
int  coerce_value(IrFunc *f, int v, const Type *to, const Type *from);
int  is_user_func(const char *name);
void load_struct_fields(IrFunc *f, int ptr, int n, int *out);
void type_layout_add(const char *type_name, char **fields, int nfields);
int  type_layout_find(const char *type_name);
void ensure_struct_fields(IrFunc *f, const char *var, const char *type_name);
void enum_const_add(const char *name, int64_t val);
int  enum_const_find(const char *name, int64_t *out);
void lower_defers_from(Compiler *c, IrModule *m, IrFunc *f, int from);
int  const_eval(AstNode *node, int64_t *out);
int  lower_expr(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);
void lower_stmt(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);

void ir_optimize_module(IrModule *mod);
bool ir_lower(Compiler *c, AstNode *program, IrModule *out);

extern int next_label_id;
extern char *rf_names[256];
extern int   rf_nfields[256];
extern int   rf_n;
extern char *loc_names[MAX_IR_LOCALS];
extern int   loc_regs[MAX_IR_LOCALS];
extern int   loc_count;
extern char *arr_names[MAX_IR_ARRAYS];
extern int   arr_base[MAX_IR_ARRAYS];
extern int   arr_len[MAX_IR_ARRAYS];
extern int   arr_count;
extern char *fld_keys[MAX_IR_FIELDS];
extern int   fld_regs[MAX_IR_FIELDS];
extern int   fld_count;
extern char *tl_names[MAX_TYPE_LAYOUTS];
extern char *tl_fields[MAX_TYPE_LAYOUTS][MAX_TYPE_FIELDS];
extern int   tl_nfields[MAX_TYPE_LAYOUTS];
extern int   tl_count;
extern char *enum_const_names[MAX_ENUM_CONSTS];
extern int64_t enum_const_vals[MAX_ENUM_CONSTS];
extern int enum_const_count;
extern int loop_cont[MAX_IR_LOOPS];
extern int loop_brk[MAX_IR_LOOPS];
extern int loop_sp;
extern AstNode *defer_nodes[MAX_IR_DEFER];
extern int defer_n;

void ptr_target_bind(int vreg, const char *name);
const char *ptr_target_lookup(int vreg);
void ptr_targets_clear(void);

#endif
extern const AstNode *user_prog;

void lower_var_decl(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);
void lower_func_decl(Compiler *c, IrModule *m, AstNode *node);
extern const Type *cur_ret_type;

uint32_t float_bits_from_f64(double d);
int local_has(const char *name);
int ptr_offset(IrFunc *f, int ptr, int bytes);
AstNode *struct_pointer_of(AstNode *obj);
int checked_elem_addr(IrFunc *f, int base, int idx, int len);
int array_len_behind_ptr(const Type *t);
int lower_addr(Compiler *c, IrModule *m, IrFunc *f, AstNode *n);

#define MAX_LVALUE_SAVES 16
typedef struct {
    AstNode **slot[MAX_LVALUE_SAVES];
    AstNode *old[MAX_LVALUE_SAVES];
    int count;
} LvalueSaves;
void lvalue_stabilize(Compiler *c, IrModule *m, IrFunc *f, AstNode *n, LvalueSaves *s);
void lvalue_restore(LvalueSaves *s);
int lower_assign(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);

int lower_expr_binop(Compiler *c, IrModule *m, IrFunc *f, AstNode *node);
int lower_expr_call(Compiler *c, IrModule *m, IrFunc *f, AstNode *node); 
