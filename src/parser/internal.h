//internal.h
#ifndef RMOX_PARSER_INTERNAL_H
#define RMOX_PARSER_INTERNAL_H
#include "../compiler.h"

#ifndef MAX_PARSE_DEPTH
#define MAX_PARSE_DEPTH 512
#endif

void advance(Compiler *c);
bool check(Compiler *c, TokenType type);
bool match(Compiler *c, TokenType type);
void consume(Compiler *c, TokenType type, const char *msg);
bool is_at_end(Compiler *c);
Token previous(Compiler *c);

void macro_define(const char *name, int64_t value);
int macro_find(const char *name, int64_t *out);
void fmacro_define(const char *name, const char *param, AstNode *body);
int fmacro_find(const char *name, const char **param_out, AstNode **body_out);

AstNode *node_new(AstKind kind, int line, int col);
char *ast_strdup(const char *start, size_t len);
AstNode *ast_subst(AstNode *node, const char *param, AstNode *arg);
AstNode *node_literal_int(int64_t v, int line, int col);
AstNode *node_literal_float(double v, int line, int col);
AstNode *node_literal_string(const char *start, int len, int line, int col);
AstNode *node_literal_char(char v, int line, int col);
AstNode *node_ident(const char *start, int len, int line, int col);

Type *type_from_token(TokenType t);
Type *parse_type(Compiler *c);
Type *parse_func_type(Compiler *c);

AstNode *parse_expression(Compiler *c);
AstNode *parse_primary(Compiler *c);
AstNode *parse_postfix(Compiler *c);
AstNode *parse_unary(Compiler *c);
AstNode *parse_binary(Compiler *c, int min_prec);
AstNode *parse_statement(Compiler *c);
AstNode *parse_block(Compiler *c);
AstNode *parse_declaration(Compiler *c);

extern Compiler *g_parse_c;
extern int parse_depth;

#endif
