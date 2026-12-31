//util.c
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void advance(Compiler *c) {
    c->previous_token = c->current_token;
    c->current_token  = lexer_next(c);
}

bool check(Compiler *c, TokenType type) {
    return c->current_token.type == type;
}

bool match(Compiler *c, TokenType type) {
    if (!check(c, type)) return false;
    advance(c);
    return true;
}

void consume(Compiler *c, TokenType type, const char *msg) {
    if (check(c, type)) {
        advance(c);
        return;
    }
    error_at(c, &c->current_token, "%s", msg);
}

bool is_at_end(Compiler *c) {
    return check(c, TOK_EOF);
}

Token previous(Compiler *c) {
    return c->previous_token;
}


#define MAX_MACROS 64
#define MAX_PARSE_DEPTH 512
static char *macro_names[MAX_MACROS];
static int64_t macro_values[MAX_MACROS];
static int macro_count = 0;
int parse_depth = 0;

static char *fmacro_names[MAX_MACROS];
static char *fmacro_params[MAX_MACROS];
static AstNode *fmacro_bodies[MAX_MACROS];
static int fmacro_count = 0;

void macro_define(const char *name, int64_t value) {
    if (!name || macro_count >= MAX_MACROS) return;
    for (int i = 0; i < macro_count; i++) {
        if (macro_names[i] && strcmp(macro_names[i], name) == 0) {
            macro_values[i] = value;
            return;
        }
    }
    macro_names[macro_count] = strndup_own(name, strlen(name));
    macro_values[macro_count] = value;
    macro_count++;
}

int macro_find(const char *name, int64_t *out) {
    if (!name) return 0;
    for (int i = 0; i < macro_count; i++) {
        if (macro_names[i] && strcmp(macro_names[i], name) == 0) {
            if (out) *out = macro_values[i];
            return 1;
        }
    }
    return 0;
}

void fmacro_define(const char *name, const char *param, AstNode *body) {
    if (!name || !param || fmacro_count >= MAX_MACROS) return;
    for (int i = 0; i < fmacro_count; i++) {
        if (fmacro_names[i] && strcmp(fmacro_names[i], name) == 0) {
            fmacro_params[i] = strndup_own(param, strlen(param));
            fmacro_bodies[i] = body;
            return;
        }
    }
    fmacro_names[fmacro_count] = strndup_own(name, strlen(name));
    fmacro_params[fmacro_count] = strndup_own(param, strlen(param));
    fmacro_bodies[fmacro_count] = body;
    fmacro_count++;
}

int fmacro_find(const char *name, const char **param_out, AstNode **body_out) {
    if (!name) return 0;
    for (int i = 0; i < fmacro_count; i++) {
        if (fmacro_names[i] && strcmp(fmacro_names[i], name) == 0) {
            if (param_out) *param_out = fmacro_params[i];
            if (body_out) *body_out = fmacro_bodies[i];
            return 1;
        }
    }
    return 0;
}



AstNode *ast_subst(AstNode *node, const char *param, AstNode *arg) {
    if (!node) return NULL;
    if (node->kind == AST_IDENT && node->as.name && param &&
        strcmp(node->as.name, param) == 0) {

        return arg;
    }

    AstNode *n = node_new(node->kind, node->line, node->col);
    n->type = node->type;
    switch (node->kind) {
        case AST_INT_LIT:
            n->as.int_val = node->as.int_val;
            break;
        case AST_FLOAT_LIT:
            n->as.float_val = node->as.float_val;
            break;
        case AST_BOOL_LIT:
            n->as.bool_val = node->as.bool_val;
            break;
        case AST_STRING_LIT:
            n->as.str_val = node->as.str_val;
            break;
        case AST_IDENT:
            n->as.name = node->as.name;
            break;
        case AST_BINARY:
        case AST_UNARY:
            n->as.binary.op = node->as.binary.op;
            n->as.binary.left = ast_subst(node->as.binary.left, param, arg);
            n->as.binary.right = ast_subst(node->as.binary.right, param, arg);
            break;
        case AST_CALL:
            n->as.call.callee = ast_subst(node->as.call.callee, param, arg);
            n->as.call.arg_count = node->as.call.arg_count;
            if (node->as.call.arg_count > 0) {
                n->as.call.args = xmalloc(sizeof(AstNode*) * (size_t)node->as.call.arg_count);
                for (int i = 0; i < node->as.call.arg_count; i++)
                    n->as.call.args[i] = ast_subst(node->as.call.args[i], param, arg);
            }
            break;
        case AST_ASSIGN:
            n->as.assign.op = node->as.assign.op;
            n->as.assign.target = ast_subst(node->as.assign.target, param, arg);
            n->as.assign.value = ast_subst(node->as.assign.value, param, arg);
            break;
        case AST_MEMBER:
        case AST_INDEX:
        case AST_DEREF:
            n->as.access.object = ast_subst(node->as.access.object, param, arg);
            n->as.access.member = node->as.access.member;
            n->as.access.index = ast_subst(node->as.access.index, param, arg);
            break;
        case AST_RETURN:
            n->as.ret_expr = ast_subst(node->as.ret_expr, param, arg);
            break;
        case AST_IF:
            n->as.if_stmt.cond = ast_subst(node->as.if_stmt.cond, param, arg);
            n->as.if_stmt.then_body = ast_subst(node->as.if_stmt.then_body, param, arg);
            n->as.if_stmt.else_body = ast_subst(node->as.if_stmt.else_body, param, arg);
            break;
        case AST_WHILE:
            n->as.while_stmt.cond = ast_subst(node->as.while_stmt.cond, param, arg);
            n->as.while_stmt.body = ast_subst(node->as.while_stmt.body, param, arg);
            break;
        case AST_BLOCK:
            n->as.block.stmt_count = node->as.block.stmt_count;
            if (node->as.block.stmt_count > 0) {
                n->as.block.stmts = xmalloc(sizeof(AstNode*) * (size_t)node->as.block.stmt_count);
                for (int i = 0; i < node->as.block.stmt_count; i++)
                    n->as.block.stmts[i] = ast_subst(node->as.block.stmts[i], param, arg);
            }
            break;
        case AST_VAR_DECL:
            n->as.var_decl.name = node->as.var_decl.name;
            n->as.var_decl.decl_type = node->as.var_decl.decl_type;
            n->as.var_decl.is_const = node->as.var_decl.is_const;
            n->as.var_decl.init = ast_subst(node->as.var_decl.init, param, arg);
            break;
        default:
            *n = *node;
            break;
    }
    return n;
}


Compiler *g_parse_c = NULL;

AstNode *node_new(AstKind kind, int line, int col) {
    Arena *ar = g_parse_c ? &g_parse_c->ast_arena : NULL;
    AstNode *n = arena_alloc(ar, sizeof(AstNode));
    memset(n, 0, sizeof(AstNode));
    n->kind = kind;
    n->line = line;
    n->col  = col;
    n->source_file = g_parse_c ? g_parse_c->filename : NULL;
    return n;
}

char *ast_strdup(const char *start, size_t len) {
    Arena *ar = g_parse_c ? &g_parse_c->ast_arena : NULL;
    return arena_strndup(ar, start, len);
}

AstNode *node_literal_int(int64_t v, int line, int col) {
    AstNode *n = node_new(AST_INT_LIT, line, col);
    n->as.int_val = v;
    return n;
}

AstNode *node_literal_float(double v, int line, int col) {
    AstNode *n = node_new(AST_FLOAT_LIT, line, col);
    n->as.float_val = v;
    return n;
}

AstNode *node_literal_string(const char *start, int len, int line, int col) {
    AstNode *n = node_new(AST_STRING_LIT, line, col);
    n->as.str_val = ast_strdup(start, (size_t)len);
    return n;
}

AstNode *node_literal_char(char v, int line, int col) {
    AstNode *n = node_new(AST_CHAR_LIT, line, col);
    n->as.char_val = v;
    return n;
}

AstNode *node_ident(const char *start, int len, int line, int col) {
    AstNode *n = node_new(AST_IDENT, line, col);
    n->as.name = ast_strdup(start, (size_t)len);
    return n;
}




Type *type_from_token(TokenType t) {
    Type *ty;
    switch (t) {
        case TOK_INT:
            ty = type_new(TYPE_INT); ty->width = 64; ty->is_unsigned = 0; return ty;
        case TOK_I8:
            ty = type_new(TYPE_INT); ty->width = 8;  ty->is_unsigned = 0; return ty;
        case TOK_I16:
            ty = type_new(TYPE_INT); ty->width = 16; ty->is_unsigned = 0; return ty;
        case TOK_I32:
            ty = type_new(TYPE_INT); ty->width = 32; ty->is_unsigned = 0; return ty;
        case TOK_I64:
            ty = type_new(TYPE_INT); ty->width = 64; ty->is_unsigned = 0; return ty;
        case TOK_U8:
            ty = type_new(TYPE_INT); ty->width = 8;  ty->is_unsigned = 1; return ty;
        case TOK_U16:
            ty = type_new(TYPE_INT); ty->width = 16; ty->is_unsigned = 1; return ty;
        case TOK_U32:
            ty = type_new(TYPE_INT); ty->width = 32; ty->is_unsigned = 1; return ty;
        case TOK_U64:
            ty = type_new(TYPE_INT); ty->width = 64; ty->is_unsigned = 1; return ty;
        case TOK_DOUBLE: return type_new(TYPE_DOUBLE);
        case TOK_FLOAT:  return type_new(TYPE_FLOAT);
        case TOK_CHAR:   return type_new(TYPE_CHAR);
        case TOK_BOOL:   return type_new(TYPE_BOOL);
        case TOK_VOID:   return type_new(TYPE_VOID);
        case TOK_STRING: return type_new(TYPE_STRING);
        default:         return type_new(TYPE_ERROR);
    }
}

//parse: func(T1, T2, ...) -> Ret   or   func(T1, T2, ...)
Type *parse_func_type(Compiler *c) {
    Type *ft = type_new(TYPE_FUNC);
    ft->return_type = type_new(TYPE_VOID);
    ft->param_count = 0;
    ft->param_types = NULL;

    consume(c, TOK_LPAREN, "expected '(' after func in type");
    if (!check(c, TOK_RPAREN)) {
        Type *params[64];
        int n = 0;
        do {
            if (n >= 64) {
                error_at(c, &c->current_token, "too many parameters in func type");
                break;
            }
            Type *pt = parse_type(c);
            if (!pt) {
                error_at(c, &c->current_token, "expected parameter type in func type");
                pt = type_new(TYPE_ERROR);
            }
            params[n++] = pt;
        } while (match(c, TOK_COMMA));
        ft->param_count = n;
        if (n > 0) {
            ft->param_types = xmalloc(sizeof(Type*) * (size_t)n);
            for (int i = 0; i < n; i++) ft->param_types[i] = params[i];
        }
    }
    consume(c, TOK_RPAREN, "expected ')' after func parameter types");
    if (match(c, TOK_ARROW)) {
        Type *ret = parse_type(c);
        if (!ret) {
            error_at(c, &c->current_token, "expected return type after '->'");
            ret = type_new(TYPE_ERROR);
        }
        ft->return_type = ret;
    }
    return ft;
}
