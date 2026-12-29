//internal.h
#ifndef RMOX_SEMANTIC_INTERNAL_H
#define RMOX_SEMANTIC_INTERNAL_H
#include "compiler.h"
Type *analyze_expr(Compiler *c, AstNode *node);
void analyze_stmt(Compiler *c, AstNode *node);
int type_assignable(Type *dst, Type *src);
void symtab_init(SymbolTable *st);
void symtab_push(SymbolTable *st);
void symtab_pop(SymbolTable *st);
Symbol *symtab_lookup(SymbolTable *st, const char *name);
Symbol *symtab_insert(Compiler *c, SymbolTable *st, const char *name, SymbolKind kind, Type *type, AstNode *node);
char *unique_local(const char *name);
void resolve_type(Compiler *c, Type *t);
int is_scalar_num(const Type *t);
int body_has_return(AstNode *n);
int is_voidptr_type(Type *t);
int is_func_ptr_type(Type *t);
extern int g_in_gc_func;
extern const char *g_current_func_name;
extern int loop_depth, switch_depth;
extern char **fn_names;
extern int fn_names_n, fn_names_cap;
extern const AstNode *top_level;
void check_type_name(Compiler *c, AstNode *node, const Type *t);
int declared_at_top(const char *name);
#endif
