//ir.h
#ifndef RMOX_IR_H
#define RMOX_IR_H

#include "compiler.h"

typedef enum {
    IR_NOP = 0,
    IR_LABEL,
    IR_IMM,
    IR_COPY,
    IR_ADD,
    IR_SUB,
    IR_MUL,
    IR_DIV,
    IR_MOD,
    IR_NEG,
    IR_NOT,
    IR_CMPEQ,
    IR_CMPNE,
    IR_CMPLT,
    IR_CMPLE,
    IR_CMPGT,
    IR_CMPGE,
    IR_AND,
    IR_OR,
    IR_LOAD,       
    IR_STORE,       
    IR_LEA_STR,
    IR_LEA_LOCAL,   
    IR_JMP,
    IR_JZ,
    IR_JNZ,
    IR_CALL,
    IR_ARG,
    IR_RET,
    IR_YIELD,
    IR_COMMENT,
} IrOp;

typedef struct {
    IrOp     op;
    int      dst; 
    int      a;     
    int      b;     
    int64_t  imm;  
    char    *name; 
} IrInst;

typedef struct {
    char    *name;
    IrInst  *insts;
    int      inst_count;
    int      inst_cap;
    int      n_vregs;
    int      n_params;
    char   **param_names;
    bool     is_gen;
    bool     is_async;
    int     *yield_labels;
    int      yield_count;
    int      ret_nfields;
    char    *ret_type_name;
} IrFunc;

typedef struct {
    IrFunc  *funcs;
    int      func_count;
    char   **strings;
    int      string_count;
} IrModule;

bool ir_lower(Compiler *c, AstNode *program, IrModule *out);
bool ir_emit(Compiler *c, IrModule *mod, const char *out_path);
bool ir_compile(Compiler *c, AstNode *program, const char *out_path);
void ir_module_free(IrModule *mod);

#endif 
