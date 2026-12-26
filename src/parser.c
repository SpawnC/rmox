//parser.c

//role: recursive-descent parser.
//builds the AST from the lexer token stream for the full language grammar.
//expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include "compiler.h"
#include <stdarg.h>


static void advance(Compiler *c) {
    c->previous_token = c->current_token;
    c->current_token  = lexer_next(c);
}

static bool check(Compiler *c, TokenType type) {
    return c->current_token.type == type;
}

static bool match(Compiler *c, TokenType type) {
    if (!check(c, type)) return false;
    advance(c);
    return true;
}

static void consume(Compiler *c, TokenType type, const char *msg) {
    if (check(c, type)) {
        advance(c);
        return;
    }
    error_at(c, &c->current_token, "%s", msg);
}

static bool is_at_end(Compiler *c) {
    return check(c, TOK_EOF);
}

static Token previous(Compiler *c) {
    return c->previous_token;
}


#define MAX_MACROS 64
static char *macro_names[MAX_MACROS];
static int64_t macro_values[MAX_MACROS];
static int macro_count = 0;


static char *fmacro_names[MAX_MACROS];
static char *fmacro_params[MAX_MACROS];
static AstNode *fmacro_bodies[MAX_MACROS];
static int fmacro_count = 0;

static void macro_define(const char *name, int64_t value) {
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

static int macro_find(const char *name, int64_t *out) {
    if (!name) return 0;
    for (int i = 0; i < macro_count; i++) {
        if (macro_names[i] && strcmp(macro_names[i], name) == 0) {
            if (out) *out = macro_values[i];
            return 1;
        }
    }
    return 0;
}

static void fmacro_define(const char *name, const char *param, AstNode *body) {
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

static int fmacro_find(const char *name, const char **param_out, AstNode **body_out) {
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

static AstNode *node_new(AstKind kind, int line, int col);


static AstNode *ast_subst(AstNode *node, const char *param, AstNode *arg) {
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


static Compiler *g_parse_c = NULL;

static AstNode *node_new(AstKind kind, int line, int col) {
    Arena *ar = g_parse_c ? &g_parse_c->ast_arena : NULL;
    AstNode *n = arena_alloc(ar, sizeof(AstNode));
    memset(n, 0, sizeof(AstNode));
    n->kind = kind;
    n->line = line;
    n->col  = col;
    n->source_file = g_parse_c ? g_parse_c->filename : NULL;
    return n;
}

static char *ast_strdup(const char *start, size_t len) {
    Arena *ar = g_parse_c ? &g_parse_c->ast_arena : NULL;
    return arena_strndup(ar, start, len);
}

static AstNode *node_literal_int(int64_t v, int line, int col) {
    AstNode *n = node_new(AST_INT_LIT, line, col);
    n->as.int_val = v;
    return n;
}

static AstNode *node_literal_float(double v, int line, int col) {
    AstNode *n = node_new(AST_FLOAT_LIT, line, col);
    n->as.float_val = v;
    return n;
}

static AstNode *node_literal_string(const char *start, int len, int line, int col) {
    AstNode *n = node_new(AST_STRING_LIT, line, col);
    n->as.str_val = ast_strdup(start, (size_t)len);
    return n;
}

static AstNode *node_literal_char(char v, int line, int col) {
    AstNode *n = node_new(AST_CHAR_LIT, line, col);
    n->as.char_val = v;
    return n;
}

static AstNode *node_ident(const char *start, int len, int line, int col) {
    AstNode *n = node_new(AST_IDENT, line, col);
    n->as.name = ast_strdup(start, (size_t)len);
    return n;
}


static AstNode *parse_expression(Compiler *c);
static AstNode *parse_statement(Compiler *c);
static AstNode *parse_block(Compiler *c);
static AstNode *parse_declaration(Compiler *c);
static Type    *parse_type(Compiler *c);


static Type *type_from_token(TokenType t) {
    switch (t) {
        case TOK_INT:    return type_new(TYPE_INT);
        case TOK_DOUBLE: return type_new(TYPE_DOUBLE);
        case TOK_FLOAT:  return type_new(TYPE_FLOAT);
        case TOK_CHAR:   return type_new(TYPE_CHAR);
        case TOK_BOOL:   return type_new(TYPE_BOOL);
        case TOK_VOID:   return type_new(TYPE_VOID);
        case TOK_STRING: return type_new(TYPE_STRING);
        case TOK_AUTO:   return type_new(TYPE_AUTO);
        default:         return NULL;
    }
}

//parse: func(T1, T2, ...) -> Ret   or   func(T1, T2, ...)
static Type *parse_func_type(Compiler *c) {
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

static Type *parse_type(Compiler *c) {

    if (check(c, TOK_INT) || check(c, TOK_DOUBLE) || check(c, TOK_FLOAT) ||
        check(c, TOK_CHAR) || check(c, TOK_BOOL)  || check(c, TOK_VOID)  ||
        check(c, TOK_STRING) || check(c, TOK_AUTO)) {
        Type *t = type_from_token(c->current_token.type);
        advance(c);
        return t;
    }

        //human-readable untyped pointers: any / voidptr
    if (check(c, TOK_ANY) || check(c, TOK_VOIDPTR)) {
        int is_any = check(c, TOK_ANY);
        advance(c);
        Type *t = type_new(TYPE_PTR);
        t->base = type_new(TYPE_VOID);
        t->name = is_any ? "any" : "voidptr";
        return t;
    }

        //bare function type: func(int) -> int
    if (match(c, TOK_FUNC)) {
        return parse_func_type(c);
    }

    if (match(c, TOK_PTR)) {
        consume(c, TOK_LBRACKET, "expected '[' after ptr");
        Type *base = parse_type(c);
        if (!base) {
            error_at(c, &c->current_token, "expected type inside ptr[]");
            return type_new(TYPE_ERROR);
        }
        consume(c, TOK_RBRACKET, "expected ']' after ptr type");
        Type *t = type_new(TYPE_PTR);
        t->base = base;
        return t;
    }


    if (match(c, TOK_ARRAY)) {
        Type *base = parse_type(c);
        if (!base) {
            error_at(c, &c->current_token, "expected element type after array");
            return type_new(TYPE_ERROR);
        }
        Type *t = type_new(TYPE_ARRAY);
        t->base = base;
        t->array_size = -1;
        if (match(c, TOK_LBRACKET)) {
            if (check(c, TOK_INT_LIT)) {
                t->array_size = (int)c->current_token.as.int_val;
                advance(c);
                if (t->array_size <= 0) {
                    error_at(c, &c->previous_token,
                             "array size must be greater than 0");
                }
            } else {
                error_at(c, &c->current_token, "expected integer size in array[]");
            }
            consume(c, TOK_RBRACKET, "expected ']' after array size");
        }
        return t;
    }


    if (match(c, TOK_DICT)) {
        Type *key = parse_type(c);
        consume(c, TOK_COLON, "expected ':' in dict type");
        Type *val = parse_type(c);
        Type *t = type_new(TYPE_DICT);
        t->key_type = key;
        t->val_type = val;
        return t;
    }


    if (check(c, TOK_IDENT)) {

        Type *t = type_new(TYPE_STRUCT);
        t->name = strndup_own(c->current_token.start, (size_t)c->current_token.length);
        advance(c);
        return t;
    }

    return NULL;
}


static AstNode *parse_primary(Compiler *c) {
    Token tok = c->current_token;

    if (match(c, TOK_INT_LIT))
        return node_literal_int(tok.as.int_val, tok.line, tok.col);
    if (match(c, TOK_FLOAT_LIT))
        return node_literal_float(tok.as.float_val, tok.line, tok.col);
    if (match(c, TOK_STRING_LIT))
        return node_literal_string(tok.start, tok.length, tok.line, tok.col);
    if (match(c, TOK_CHAR_LIT))
        return node_literal_char(tok.as.char_val, tok.line, tok.col);
    if (match(c, TOK_TRUE)) {
        AstNode *n = node_new(AST_BOOL_LIT, tok.line, tok.col);
        n->as.bool_val = true;
        return n;
    }
    if (match(c, TOK_FALSE)) {
        AstNode *n = node_new(AST_BOOL_LIT, tok.line, tok.col);
        n->as.bool_val = false;
        return n;
    }
    if (match(c, TOK_NULL)) {
        return node_new(AST_NULL, tok.line, tok.col);
    }
        //zero - human null/zero (int 0; assignable to ptr/string in semantic)
    if (match(c, TOK_ZERO)) {
        AstNode *n = node_new(AST_INT_LIT, tok.line, tok.col);
        n->as.int_val = 0;
        n->type = type_new(TYPE_INT);
        return n;
    }
    if (match(c, TOK_IDENT)) {
        char tmp[128];
        int nlen = tok.length < 127 ? tok.length : 127;
        memcpy(tmp, tok.start, (size_t)nlen);
        tmp[nlen] = '\0';
        int64_t mv = 0;
        if (macro_find(tmp, &mv))
            return node_literal_int(mv, tok.line, tok.col);
        return node_ident(tok.start, tok.length, tok.line, tok.col);
    }

    if (match(c, TOK_LPAREN)) {
        AstNode *expr = parse_expression(c);
        consume(c, TOK_RPAREN, "expected ')' after expression");
        return expr;
    }


    if (match(c, TOK_LBRACE)) {
        AstNode *n = node_new(AST_STRUCT_LIT, previous(c).line, previous(c).col);
        AstNode **elems = NULL;
        int count = 0;
        if (!check(c, TOK_RBRACE)) {
            do {
                elems = xrealloc(elems, sizeof(AstNode*) * (count + 1));
                elems[count++] = parse_expression(c);
            } while (match(c, TOK_COMMA));
        }
        consume(c, TOK_RBRACE, "expected '}' after literal");
        n->as.block.stmts = elems;
        n->as.block.stmt_count = count;
        return n;
    }


    if (match(c, TOK_SIZEOF)) {
        consume(c, TOK_LPAREN, "expected '(' after sizeof");
        AstNode *n = node_new(AST_SIZEOF, previous(c).line, previous(c).col);
        n->as.binary.left = parse_expression(c);
        consume(c, TOK_RPAREN, "expected ')' after sizeof");
        return n;
    }


    if (match(c, TOK_AT)) {
        Token name = c->current_token;
        consume(c, TOK_IDENT, "expected identifier after @");

        AstNode *callee = node_ident(name.start, name.length, name.line, name.col);

        if (match(c, TOK_LBRACKET)) {

            while (!check(c, TOK_RBRACKET) && !is_at_end(c)) advance(c);
            consume(c, TOK_RBRACKET, "expected ']' after @type");
        }
        AstNode *call = node_new(AST_CALL, name.line, name.col);
        call->as.call.callee = callee;
        call->as.call.args = NULL;
        call->as.call.arg_count = 0;
        if (match(c, TOK_LPAREN)) {
            AstNode **args = NULL;
            int count = 0;
            if (!check(c, TOK_RPAREN)) {
                do {
                    args = xrealloc(args, sizeof(AstNode*) * (count + 1));
                    args[count++] = parse_expression(c);
                } while (match(c, TOK_COMMA));
            }
            consume(c, TOK_RPAREN, "expected ')' after @call arguments");
            call->as.call.args = args;
            call->as.call.arg_count = count;
        }
        return call;
    }

    error_at(c, &c->current_token, "expected expression");
    advance(c);
    return node_new(AST_INT_LIT, tok.line, tok.col);
}

static AstNode *parse_postfix(Compiler *c) {
    AstNode *expr = parse_primary(c);

    for (;;) {
        if (match(c, TOK_LPAREN)) {

            AstNode **args = NULL;
            int count = 0;
            if (!check(c, TOK_RPAREN)) {
                do {
                    args = xrealloc(args, sizeof(AstNode*) * (count + 1));
                    args[count++] = parse_expression(c);
                } while (match(c, TOK_COMMA));
            }
            consume(c, TOK_RPAREN, "expected ')' after arguments");


            if (expr->kind == AST_IDENT && expr->as.name && count >= 1) {
                const char *param = NULL;
                AstNode *body = NULL;
                if (fmacro_find(expr->as.name, &param, &body) && body) {
                    if (count != 1)
                        error_at(c, &c->current_token,
                                 "function-like macro expects exactly 1 argument");
                    expr = ast_subst(body, param, args[0]);
                    continue;
                }
            }

            AstNode *call = node_new(AST_CALL, expr->line, expr->col);
            call->as.call.callee = expr;
            call->as.call.args = args;
            call->as.call.arg_count = count;
            expr = call;
        }
        else if (match(c, TOK_LBRACKET)) {
            AstNode *idx = node_new(AST_INDEX, expr->line, expr->col);
            idx->as.access.object = expr;
            idx->as.access.index  = parse_expression(c);
            consume(c, TOK_RBRACKET, "expected ']' after index");
            expr = idx;
        }
        else if (match(c, TOK_DOT)) {
            Token name = c->current_token;
            consume(c, TOK_IDENT, "expected field name after '.'");
            AstNode *mem = node_new(AST_MEMBER, expr->line, expr->col);
            mem->as.access.object = expr;
            mem->as.access.member = strndup_own(name.start, (size_t)name.length);
            expr = mem;
        }
        else if (check(c, TOK_CARET)) {
                        //disambiguate postfix deref p^ vs binary XOR a ^ b:
            //look one token past the caret without consuming permanently.
            const char *save_cur = c->current;
            int save_line = c->line, save_col = c->col;
            Token save_tok = c->current_token;
            Token save_prev = c->previous_token;
            advance(c);
            TokenType after = c->current_token.type;
            c->current = save_cur;
            c->line = save_line;
            c->col = save_col;
            c->current_token = save_tok;
            c->previous_token = save_prev;
            int binary = (
                after == TOK_IDENT || after == TOK_INT_LIT || after == TOK_FLOAT_LIT ||
                after == TOK_STRING_LIT || after == TOK_CHAR_LIT ||
                after == TOK_LPAREN || after == TOK_TRUE || after == TOK_FALSE ||
                after == TOK_MINUS || after == TOK_BANG || after == TOK_TILDE ||
                after == TOK_STAR || after == TOK_AMP
            );
            if (binary)
                break; //leave ^ for parse_binary XOR
            advance(c); //consume postfix ^
            AstNode *d = node_new(AST_DEREF, expr->line, expr->col);
            d->as.access.object = expr;
            expr = d;
        }
        else if (match(c, TOK_INC) || match(c, TOK_DEC)) {

            AstNode *u = node_new(AST_UNARY, expr->line, expr->col);
            u->as.binary.op = previous(c).type;
            u->as.binary.left = expr;
            expr = u;
        }
        else if (match(c, TOK_BANG_BANG)) {

            AstNode *u = node_new(AST_UNARY, expr->line, expr->col);
            u->as.binary.op = TOK_BANG_BANG;
            u->as.binary.left = expr;
            expr = u;
        }
        else break;
    }
    return expr;
}

static AstNode *parse_unary(Compiler *c) {

    if (match(c, TOK_AWAIT)) {
        AstNode *n = node_new(AST_AWAIT, previous(c).line, previous(c).col);
        n->as.ret_expr = parse_unary(c);
        return n;
    }

    if (match(c, TOK_SPAWN)) {
        AstNode *n = node_new(AST_SPAWN, previous(c).line, previous(c).col);
        n->as.ret_expr = parse_unary(c);
        return n;
    }
    if (match(c, TOK_NOT) || match(c, TOK_BANG) || match(c, TOK_MINUS) ||
        match(c, TOK_TILDE) || match(c, TOK_AMP) || match(c, TOK_STAR) ||
        match(c, TOK_INC) || match(c, TOK_DEC)) {
        TokenType op = previous(c).type;
        AstNode *right = parse_unary(c);
        AstNode *n = node_new(AST_UNARY, previous(c).line, previous(c).col);
        n->as.binary.op = op;
        n->as.binary.right = right;
        return n;
    }
    return parse_postfix(c);
}

static AstNode *parse_binary(Compiler *c, int min_prec);

static int get_precedence(TokenType op) {
    //c-like: higher number = tighter binding

    switch (op) {
        case TOK_OR:                      return 1;  //||

        case TOK_AND:                     return 2;  //&&

        case TOK_PIPE:                    return 3;  //|

        case TOK_CARET: case TOK_CARET_BIT: return 4; //^

        case TOK_AMP:                     return 5;  //&

        case TOK_EQEQ: case TOK_NEQ:      return 6;
        case TOK_LT: case TOK_GT:
        case TOK_LTE: case TOK_GTE:       return 7;
        case TOK_LSHIFT: case TOK_RSHIFT: return 8;
        case TOK_PLUS: case TOK_MINUS:    return 9;
        case TOK_STAR: case TOK_SLASH:
        case TOK_PERCENT:                 return 10;
        default: return 0;
    }
}

static AstNode *parse_binary(Compiler *c, int min_prec) {
    AstNode *left = parse_unary(c);

    for (;;) {
        TokenType op = c->current_token.type;
        int prec = get_precedence(op);
        if (prec < min_prec) break;


        if (op == TOK_OR && check(c, TOK_OR)) {

        }
        if (op == TOK_OR) {

            Token save = c->current_token;
            advance(c);
            if (check(c, TOK_LBRACE)) {
                AstNode *handler = parse_block(c);
                AstNode *n = node_new(AST_OR_HANDLER, left->line, left->col);
                n->as.binary.left = left;
                n->as.binary.right = handler;
                left = n;
                continue;
            }

            AstNode *right = parse_binary(c, prec + 1);
            AstNode *bin = node_new(AST_BINARY, left->line, left->col);
            bin->as.binary.op = TOK_OR;
            bin->as.binary.left = left;
            bin->as.binary.right = right;
            left = bin;
            (void)save;
            continue;
        }

        advance(c);
        AstNode *right = parse_binary(c, prec + 1);

        AstNode *bin = node_new(AST_BINARY, left->line, left->col);
        bin->as.binary.op = op;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static AstNode *parse_assignment(Compiler *c) {
    AstNode *expr = parse_binary(c, 1);

    if (match(c, TOK_EQ) || match(c, TOK_PLUS_EQ) || match(c, TOK_MINUS_EQ) ||
        match(c, TOK_STAR_EQ) || match(c, TOK_SLASH_EQ) || match(c, TOK_PERCENT_EQ) ||
        match(c, TOK_AMP_EQ) || match(c, TOK_PIPE_EQ) || match(c, TOK_CARET_EQ) ||
        match(c, TOK_LSHIFT_EQ) || match(c, TOK_RSHIFT_EQ)) {
        TokenType op = previous(c).type;
        AstNode *value = parse_assignment(c);
        AstNode *n = node_new(AST_ASSIGN, expr->line, expr->col);
        n->as.assign.target = expr;
        n->as.assign.value  = value;
        n->as.assign.op     = op;
        return n;
    }
    return expr;
}

static AstNode *parse_expression(Compiler *c) {
    return parse_assignment(c);
}


static AstNode *parse_block(Compiler *c) {
    AstNode *block = node_new(AST_BLOCK, c->current_token.line, c->current_token.col);
    consume(c, TOK_LBRACE, "expected '{'");

    AstNode **stmts = NULL;
    int count = 0;

    while (!check(c, TOK_RBRACE) && !is_at_end(c)) {
        stmts = xrealloc(stmts, sizeof(AstNode*) * (count + 1));
        stmts[count++] = parse_declaration(c);
    }
    consume(c, TOK_RBRACE, "expected '}'");

    block->as.block.stmts = stmts;
    block->as.block.stmt_count = count;
    return block;
}

static AstNode *parse_if(Compiler *c) {
    AstNode *n = node_new(AST_IF, previous(c).line, previous(c).col);
    consume(c, TOK_LPAREN, "expected '(' after if");
    n->as.if_stmt.cond = parse_expression(c);
    consume(c, TOK_RPAREN, "expected ')' after condition");
    n->as.if_stmt.then_body = parse_statement(c);

    if (match(c, TOK_ELIF)) {

        n->as.if_stmt.else_body = parse_if(c);
    } else if (match(c, TOK_ELSE)) {
        n->as.if_stmt.else_body = parse_statement(c);
    }
    return n;
}

static AstNode *parse_while(Compiler *c) {
    AstNode *n = node_new(AST_WHILE, previous(c).line, previous(c).col);
    consume(c, TOK_LPAREN, "expected '(' after while");
    n->as.while_stmt.cond = parse_expression(c);
    consume(c, TOK_RPAREN, "expected ')' after condition");
    n->as.while_stmt.body = parse_statement(c);
    return n;
}

static AstNode *parse_for(Compiler *c) {


    int line = previous(c).line, col = previous(c).col;
    consume(c, TOK_LPAREN, "expected '(' after for");

    Type *var_type = NULL;
    char *var_name = NULL;
    bool possible_for_in = false;

    if (match(c, TOK_VAR)) {
        var_type = parse_type(c);
        if (check(c, TOK_IDENT)) {
            Token name = c->current_token;
            advance(c);
            var_name = strndup_own(name.start, (size_t)name.length);
            possible_for_in = true;
        }
    } else if (check(c, TOK_IDENT)) {
        Token first = c->current_token;
        advance(c);
        if (check(c, TOK_IDENT)) {

            var_type = type_new(TYPE_STRUCT);
            var_type->name = strndup_own(first.start, (size_t)first.length);
            Token name = c->current_token;
            advance(c);
            var_name = strndup_own(name.start, (size_t)name.length);
            possible_for_in = true;
        } else {
            var_name = strndup_own(first.start, (size_t)first.length);
            possible_for_in = true;
        }
    }

    if (possible_for_in && match(c, TOK_IN)) {
        AstNode *n = node_new(AST_FOR_IN, line, col);
        n->as.for_in.var_name = var_name;
        n->as.for_in.var_type = var_type;
        n->as.for_in.iterable = parse_expression(c);
        consume(c, TOK_RPAREN, "expected ')' after for-in");
        n->as.for_in.body = parse_statement(c);
        return n;
    }


    AstNode *n = node_new(AST_FOR, line, col);

    if (var_name && var_type) {
        //typed for (int i = 0; ...) or for (T i in ...) already handled

        AstNode *init = node_new(AST_VAR_DECL, line, col);
        init->as.var_decl.name = var_name;
        init->as.var_decl.decl_type = var_type;
        init->as.var_decl.is_const = false;
        if (match(c, TOK_EQ)) {
            init->as.var_decl.init = parse_expression(c);
        }
        n->as.for_stmt.init = init;
        consume(c, TOK_SEMI, "expected ';' after for init");
    } else if (var_name && !var_type) {
        //for (i = 0; ...) - assignment, not a new declaration

        //rebuild expression starting from the ident we already consumed

        AstNode *id = node_new(AST_IDENT, line, col);
        id->as.name = var_name;
        if (match(c, TOK_EQ) || match(c, TOK_PLUS_EQ) || match(c, TOK_MINUS_EQ) ||
            match(c, TOK_STAR_EQ) || match(c, TOK_SLASH_EQ) || match(c, TOK_PERCENT_EQ) ||
            match(c, TOK_AMP_EQ) || match(c, TOK_PIPE_EQ) || match(c, TOK_CARET_EQ) ||
            match(c, TOK_LSHIFT_EQ) || match(c, TOK_RSHIFT_EQ)) {
            TokenType op = previous(c).type;
            AstNode *asg = node_new(AST_ASSIGN, line, col);
            asg->as.assign.target = id;
            asg->as.assign.op = op;
            asg->as.assign.value = parse_expression(c);
            n->as.for_stmt.init = asg;
        } else {
            n->as.for_stmt.init = id;
        }
        consume(c, TOK_SEMI, "expected ';' after for init");
    } else {
                //for (i = 0; ...) - expression/assignment, not a new declaration
        if (!check(c, TOK_SEMI) && !check(c, TOK_RPAREN)) {
            n->as.for_stmt.init = parse_expression(c);
            match(c, TOK_SEMI);
        } else {
            match(c, TOK_SEMI);
        }
    }

    if (!check(c, TOK_SEMI) && !check(c, TOK_RPAREN)) {
        n->as.for_stmt.cond = parse_expression(c);
    }
    match(c, TOK_SEMI);
    if (!check(c, TOK_RPAREN)) {
        n->as.for_stmt.step = parse_expression(c);
    }
    consume(c, TOK_RPAREN, "expected ')' after for clauses");
    n->as.for_stmt.body = parse_statement(c);
    return n;
}

static AstNode *parse_return(Compiler *c) {
    AstNode *n = node_new(AST_RETURN, previous(c).line, previous(c).col);
    if (!check(c, TOK_SEMI)) {
        n->as.ret_expr = parse_expression(c);
    }
    consume(c, TOK_SEMI, "expected ';' after return");
    return n;
}

static AstNode *parse_switch(Compiler *c) {
    AstNode *n = node_new(AST_SWITCH, previous(c).line, previous(c).col);
    n->as.switch_stmt.cases = NULL;
    n->as.switch_stmt.case_count = 0;
    n->as.switch_stmt.default_body = NULL;
    consume(c, TOK_LPAREN, "expected '(' after switch");
    n->as.switch_stmt.cond = parse_expression(c);
    consume(c, TOK_RPAREN, "expected ')' after switch condition");
    consume(c, TOK_LBRACE, "expected '{' after switch");
    while (!check(c, TOK_RBRACE) && !is_at_end(c)) {
        if (match(c, TOK_CASE)) {

            AstNode *vals[32];
            int nvals = 0;
            vals[nvals++] = parse_expression(c);
            while (match(c, TOK_COMMA) && nvals < 32)
                vals[nvals++] = parse_expression(c);
            consume(c, TOK_COLON, "expected ':' after case value");
            AstNode *blk = node_new(AST_BLOCK, previous(c).line, previous(c).col);
            blk->as.block.stmts = NULL;
            blk->as.block.stmt_count = 0;
            while (!check(c, TOK_CASE) && !check(c, TOK_DEFAULT) &&
                   !check(c, TOK_RBRACE) && !is_at_end(c)) {
                AstNode *st = parse_declaration(c);
                if (st) {
                    blk->as.block.stmts = xrealloc(blk->as.block.stmts,
                        sizeof(AstNode*) * (blk->as.block.stmt_count + 1));
                    blk->as.block.stmts[blk->as.block.stmt_count++] = st;
                } else break;
            }
            for (int vi = 0; vi < nvals; vi++) {
                AstNode *cs = node_new(AST_CASE, previous(c).line, previous(c).col);
                cs->as.case_stmt.value = vals[vi];
                cs->as.case_stmt.body = blk;
                n->as.switch_stmt.cases = xrealloc(n->as.switch_stmt.cases,
                    sizeof(AstNode*) * (n->as.switch_stmt.case_count + 1));
                n->as.switch_stmt.cases[n->as.switch_stmt.case_count++] = cs;
            }
        } else if (match(c, TOK_DEFAULT)) {
            if (n->as.switch_stmt.default_body) {
                Token tok = previous(c);
                error_at(c, &tok, "multiple default labels in switch");
            }
            consume(c, TOK_COLON, "expected ':' after default");
            AstNode *blk = node_new(AST_BLOCK, previous(c).line, previous(c).col);
            blk->as.block.stmts = NULL;
            blk->as.block.stmt_count = 0;
            while (!check(c, TOK_CASE) && !check(c, TOK_DEFAULT) &&
                   !check(c, TOK_RBRACE) && !is_at_end(c)) {
                AstNode *st = parse_declaration(c);
                if (st) {
                    blk->as.block.stmts = xrealloc(blk->as.block.stmts,
                        sizeof(AstNode*) * (blk->as.block.stmt_count + 1));
                    blk->as.block.stmts[blk->as.block.stmt_count++] = st;
                } else break;
            }
            n->as.switch_stmt.default_body = blk;
        } else {
            error_at(c, &c->current_token, "expected 'case' or 'default' in switch");
            advance(c);
        }
    }
    consume(c, TOK_RBRACE, "expected '}' after switch");
    return n;
}

static AstNode *parse_statement(Compiler *c) {
    if (match(c, TOK_IF))     return parse_if(c);
    if (match(c, TOK_WHILE))  return parse_while(c);
    if (match(c, TOK_FOR))    return parse_for(c);
    if (match(c, TOK_SWITCH)) return parse_switch(c);
    if (match(c, TOK_RETURN)) return parse_return(c);
    if (match(c, TOK_BREAK)) {
        AstNode *n = node_new(AST_BREAK, previous(c).line, previous(c).col);
        consume(c, TOK_SEMI, "expected ';' after break");
        return n;
    }
    if (match(c, TOK_CONTINUE)) {
        AstNode *n = node_new(AST_CONTINUE, previous(c).line, previous(c).col);
        consume(c, TOK_SEMI, "expected ';' after continue");
        return n;
    }
    if (match(c, TOK_DEFER)) {
        AstNode *n = node_new(AST_DEFER, previous(c).line, previous(c).col);
        n->as.defer_stmt = parse_statement(c);
        return n;
    }


    if (match(c, TOK_YIELD)) {
        AstNode *n = node_new(AST_YIELD, previous(c).line, previous(c).col);
        if (!check(c, TOK_SEMI))
            n->as.ret_expr = parse_expression(c);
        consume(c, TOK_SEMI, "expected ';' after yield");
        return n;
    }


    if (check(c, TOK_IDENT) && c->current_token.length == 5 &&
        memcmp(c->current_token.start, "throw", 5) == 0) {
        advance(c);
        AstNode *n = node_new(AST_THROW, previous(c).line, previous(c).col);
        if (!check(c, TOK_SEMI))
            n->as.ret_expr = parse_expression(c);
        consume(c, TOK_SEMI, "expected ';' after throw");
        return n;
    }


    if (match(c, TOK_UNSAFE)) {
        AstNode *n = node_new(AST_UNSAFE_BLOCK, previous(c).line, previous(c).col);
        n->as.defer_stmt = parse_block(c);
        return n;
    }


    if (match(c, TOK_SPAWN)) {
        AstNode *n = node_new(AST_SPAWN, previous(c).line, previous(c).col);
        n->as.ret_expr = parse_expression(c);
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_AWAIT)) {
        AstNode *n = node_new(AST_AWAIT, previous(c).line, previous(c).col);
        n->as.ret_expr = parse_expression(c);
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_ASM)) {
        AstNode *n = node_new(AST_ASM, previous(c).line, previous(c).col);
        n->as.asm_stmt.code = NULL;
        n->as.asm_stmt.is_block = true;

        if (match(c, TOK_LBRACE)) {
            //capture raw text between braces for both NASM emit and -native.
            //prefer a single string literal if that is the whole body.
            if (check(c, TOK_STRING_LIT)) {
                Token st = c->current_token;
                advance(c);
                n->as.asm_stmt.code = strndup_own(st.start, (size_t)st.length);
                consume(c, TOK_RBRACE, "expected '}' after asm block");
            } else {
                const char *start = c->current_token.start;
                int depth = 1;
                while (!is_at_end(c) && depth > 0) {
                    if (check(c, TOK_LBRACE)) { depth++; advance(c); }
                    else if (check(c, TOK_RBRACE)) {
                        depth--;
                        if (depth == 0) break;
                        advance(c);
                    } else {
                        advance(c);
                    }
                }
                const char *end = c->current_token.start;
                if (end > start) {
                    n->as.asm_stmt.code = strndup_own(start, (size_t)(end - start));
                } else {
                    n->as.asm_stmt.code = strndup_own("; empty asm block", 17);
                }
                consume(c, TOK_RBRACE, "expected '}' after asm block");
            }
            n->as.asm_stmt.is_block = true;
        } else if (match(c, TOK_LPAREN)) {

            if (check(c, TOK_STRING_LIT)) {
                Token st = c->current_token;
                advance(c);
                n->as.asm_stmt.code = strndup_own(st.start, (size_t)st.length);
            } else {
                error_at(c, &c->current_token, "expected string literal in asm()");
                n->as.asm_stmt.code = strndup_own("", 0);
            }
            n->as.asm_stmt.is_block = false;
            consume(c, TOK_RPAREN, "expected ')' after asm string");
            match(c, TOK_SEMI);
        } else {
            error_at(c, &c->current_token, "expected '{' or '(' after asm/__asm__");
            n->as.asm_stmt.code = strndup_own("", 0);
        }
        return n;
    }

    if (check(c, TOK_LBRACE)) return parse_block(c);


    AstNode *expr = parse_expression(c);
    consume(c, TOK_SEMI, "expected ';' after expression");
    AstNode *n = node_new(AST_EXPR_STMT, expr->line, expr->col);
    n->as.binary.left = expr;
    return n;
}


static AstNode *parse_var_decl(Compiler *c, bool is_const, bool is_static) {
    Token name_tok;
    Type *ty = NULL;


    if (check(c, TOK_IDENT) && !is_const) {

    }

    ty = parse_type(c);
    if (!ty && !check(c, TOK_IDENT)) {
        error_at(c, &c->current_token, "expected type or identifier in declaration");
        return NULL;
    }

    name_tok = c->current_token;
    consume(c, TOK_IDENT, "expected variable name");

    AstNode *n = node_new(is_const ? AST_CONST_DECL : AST_VAR_DECL,
                          name_tok.line, name_tok.col);
    n->as.var_decl.name = strndup_own(name_tok.start, (size_t)name_tok.length);
    n->as.var_decl.decl_type = ty;
    n->as.var_decl.is_const = is_const;
    n->as.var_decl.is_static = is_static;

    if (match(c, TOK_EQ)) {
        n->as.var_decl.init = parse_expression(c);
    } else if (is_const) {
        error_at(c, &c->current_token, "const must be initialized");
    }

    consume(c, TOK_SEMI, "expected ';' after declaration");
    return n;
}

static AstNode *parse_func(Compiler *c) {


    Token name_tok;
    Type *ret = NULL;

    if (check(c, TOK_IDENT)) {

        Token t0 = c->current_token;
        const char *save_current = c->current;
        Token save_prev = c->previous_token;
        int save_line = c->line;
        int save_col = c->col;
        advance(c);
        if (check(c, TOK_IDENT)) {
            ret = type_new(TYPE_STRUCT);
            ret->name = strndup_own(t0.start, (size_t)t0.length);

        } else {

            c->current = save_current;
            c->previous_token = save_prev;
            c->current_token = t0;
            c->line = save_line;
            c->col = save_col;
        }
    } else {
        Type *t = parse_type(c);
        if (t) ret = t;
    }

    name_tok = c->current_token;
    consume(c, TOK_IDENT, "expected function name");

    AstNode *n = node_new(AST_FUNC_DECL, name_tok.line, name_tok.col);
    n->as.func.name = strndup_own(name_tok.start, (size_t)name_tok.length);
    if (!ret) {
                //bare func main() defaults to int exit code
        if (n->as.func.name && strcmp(n->as.func.name, "main") == 0)
            ret = type_new(TYPE_INT);
        else
            ret = type_new(TYPE_VOID);
    }
    n->as.func.return_type = ret;
    n->as.func.is_gen = false;
    n->as.func.is_async = false;
    n->as.func.is_gc = false;
    n->as.func.is_export = false;
    n->as.func.tier = 0;

    consume(c, TOK_LPAREN, "expected '(' after function name");


    char **pnames = NULL;
    Type **ptypes = NULL;
    int pcount = 0;

    if (!check(c, TOK_RPAREN)) {
        do {
            Type *pt = parse_type(c);
            Token pn = c->current_token;
            consume(c, TOK_IDENT, "expected parameter name");
            pnames = xrealloc(pnames, sizeof(char*) * (pcount + 1));
            ptypes = xrealloc(ptypes, sizeof(Type*) * (pcount + 1));
            pnames[pcount] = strndup_own(pn.start, (size_t)pn.length);
            ptypes[pcount] = pt;
            pcount++;
        } while (match(c, TOK_COMMA));
    }
    consume(c, TOK_RPAREN, "expected ')' after parameters");

    n->as.func.param_names = pnames;
    n->as.func.param_types = ptypes;
    n->as.func.param_count = pcount;


    if (match(c, TOK_ARROW)) {
        if (check(c, TOK_LBRACE) || is_at_end(c)) {
            error_at(c, &c->current_token, "expected return type after '->'");
            n->as.func.return_type = type_new(TYPE_ERROR);
        } else {
            Type *rt = parse_type(c);
            if (!rt) {
                error_at(c, &c->current_token, "expected return type after '->'");
                rt = type_new(TYPE_ERROR);
            }
            n->as.func.return_type = rt;
        }
    }

    //prototype: func f(int x) -> int;
    if (match(c, TOK_SEMI)) {
        n->as.func.body = NULL;
        return n;
    }
    n->as.func.body = parse_block(c);
    return n;
}

static AstNode *parse_declaration(Compiler *c) {


    if (match(c, TOK_HASH)) {
        if (match(c, TOK_OVERRIDE) || (check(c, TOK_IDENT) &&
            c->current_token.length == 8 && memcmp(c->current_token.start, "override", 8) == 0)) {
            if (check(c, TOK_IDENT) && c->current_token.length == 8)
                advance(c);
            Token name = c->current_token;
            if (!check(c, TOK_IDENT)) {
                error_at(c, &c->current_token, "expected macro name after #override");
                return node_new(AST_MACRO_OVERRIDE, previous(c).line, previous(c).col);
            }
            advance(c);
            char *tmp = strndup_own(name.start, (size_t)name.length);


            if (match(c, TOK_LPAREN)) {
                Token param = c->current_token;
                if (!check(c, TOK_IDENT)) {
                    error_at(c, &c->current_token, "expected parameter name in macro");
                    return node_new(AST_MACRO_OVERRIDE, name.line, name.col);
                }
                advance(c);
                consume(c, TOK_RPAREN, "expected ')' after macro parameter");
                AstNode *body = parse_expression(c);
                char *ptmp = strndup_own(param.start, (size_t)param.length);
                fmacro_define(tmp, ptmp, body);
                match(c, TOK_SEMI);
                AstNode *m = node_new(AST_MACRO_OVERRIDE, name.line, name.col);
                m->as.name = strndup_own(name.start, (size_t)name.length);
                return m;
            }


            int64_t val = 0;
            if (check(c, TOK_MINUS)) {
                advance(c);
                if (check(c, TOK_INT_LIT)) {
                    val = -c->current_token.as.int_val;
                    advance(c);
                }
            } else if (check(c, TOK_INT_LIT)) {
                val = c->current_token.as.int_val;
                advance(c);
            }
            macro_define(tmp, val);
            match(c, TOK_SEMI);
            AstNode *m = node_new(AST_MACRO_OVERRIDE, name.line, name.col);
            m->as.name = strndup_own(name.start, (size_t)name.length);
            return m;
        }
    }

    if (match(c, TOK_VAR))    return parse_var_decl(c, false, false);
    if (match(c, TOK_CONST))  return parse_var_decl(c, true, false);
    if (match(c, TOK_STATIC)) {
        if (match(c, TOK_VAR)) return parse_var_decl(c, false, true);
        error_at(c, &c->current_token, "expected 'var' after static");
        return NULL;
    }
    if (match(c, TOK_FUNC))   return parse_func(c);


    if (match(c, TOK_GEN)) {
        match(c, TOK_FUNC);
        AstNode *fn = parse_func(c);
        if (fn) fn->as.func.is_gen = true;
        return fn;
    }


    if (match(c, TOK_ASYNC)) {
        match(c, TOK_FUNC);
        AstNode *fn = parse_func(c);
        if (fn) fn->as.func.is_async = true;
        return fn;
    }

    if (match(c, TOK_GC)) {
        match(c, TOK_FUNC);
        AstNode *fn = parse_func(c);
        if (fn) fn->as.func.is_gc = true;
        return fn;
    }


    if (match(c, TOK_TIER0) || match(c, TOK_TIER1) || match(c, TOK_TIER2)) {
        int tier = 0;
        TokenType tt = previous(c).type;
        if (tt == TOK_TIER1) tier = 1;
        else if (tt == TOK_TIER2) tier = 2;
        match(c, TOK_FUNC);
        AstNode *fn = parse_func(c);
        if (fn) fn->as.func.tier = tier;
        return fn;
    }


    if (match(c, TOK_USE)) {
        match(c, TOK_CAPABILITY);
        AstNode *n = node_new(AST_CAPABILITY_USE, previous(c).line, previous(c).col);
        if (check(c, TOK_IDENT) || check(c, TOK_STRING_LIT)) {
            Token t = c->current_token;
            n->as.name = strndup_own(t.start, (size_t)t.length);
            advance(c);
        }
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_IMPORT) || match(c, TOK_INCLUDE)) {
        //import "x" / include "x" / include <stdio>
        AstNode *n = node_new(AST_IMPORT, previous(c).line, previous(c).col);
        n->as.import.path = NULL;
        n->as.import.angled = 0;
        if (match(c, TOK_LT)) {
            //include <stdio> or <stdio.rmh>
            n->as.import.angled = 1;
            char buf[512];
            size_t bl = 0;
            buf[0] = 0;
            while (!check(c, TOK_GT) && !check(c, TOK_EOF) && !check(c, TOK_SEMI)) {
                Token t = c->current_token;
                if (t.length <= 0) { advance(c); continue; }
                if (bl + (size_t)t.length + 1 >= sizeof buf) break;
                memcpy(buf + bl, t.start, (size_t)t.length);
                bl += (size_t)t.length;
                buf[bl] = 0;
                advance(c);
            }
            if (!match(c, TOK_GT))
                error_at(c, &c->current_token, "expected '>' after include path");
            if (bl > 0)
                n->as.import.path = strndup_own(buf, bl);
        } else if (check(c, TOK_STRING_LIT)) {
            Token t = c->current_token;
            n->as.import.path = strndup_own(t.start, (size_t)t.length);
            advance(c);
        } else if (check(c, TOK_IDENT)) {
            Token t = c->current_token;
            n->as.import.path = strndup_own(t.start, (size_t)t.length);
            advance(c);
            while (match(c, TOK_DOT) && check(c, TOK_IDENT)) {
                advance(c);
            }
        }
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_EXPORT)) {
        AstNode *d = parse_declaration(c);
        if (d && d->kind == AST_FUNC_DECL)
            d->as.func.is_export = true;
        return d;
    }


    if (match(c, TOK_TYPEDEF)) {
        AstNode *n = node_new(AST_TYPEDEF, previous(c).line, previous(c).col);
        Type *base = parse_type(c);
        Token alias = c->current_token;
        if (check(c, TOK_IDENT)) {
            advance(c);
            n->as.name = strndup_own(alias.start, (size_t)alias.length);
            n->type = base;
        }
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_STRUCT)) {
        Token name = c->current_token;
        consume(c, TOK_IDENT, "expected struct name");
        AstNode *n = node_new(AST_STRUCT_DECL, name.line, name.col);
        n->as.struct_decl.name = strndup_own(name.start, (size_t)name.length);
        n->as.struct_decl.fields = NULL;
        n->as.struct_decl.field_count = 0;

        consume(c, TOK_LBRACE, "expected '{' after struct name");
        while (!check(c, TOK_RBRACE) && !is_at_end(c)) {
                        //recover from garbage tokens without spinning forever
            if (check(c, TOK_RPAREN) || check(c, TOK_RBRACKET) || check(c, TOK_SEMI)) {
                error_at(c, &c->current_token, "unexpected token in struct body");
                advance(c);
                continue;
            }
            Type *ft = parse_type(c);
            if (!ft || ft->kind == TYPE_ERROR) {
                error_at(c, &c->current_token, "expected field type in struct");
                                //skip one token to guarantee progress
                if (!is_at_end(c) && !check(c, TOK_RBRACE))
                    advance(c);
                continue;
            }
            if (!check(c, TOK_IDENT)) {
                error_at(c, &c->current_token, "expected field name");
                if (!is_at_end(c) && !check(c, TOK_RBRACE))
                    advance(c);
                continue;
            }
            Token fn = c->current_token;
            advance(c);
            if (!match(c, TOK_SEMI)) {
                error_at(c, &c->current_token, "expected ';' after field");
                                //keep going; do not hang
            }

            n->as.struct_decl.fields = xrealloc(n->as.struct_decl.fields,
                sizeof(StructField) * (n->as.struct_decl.field_count + 1));
            StructField *f = &n->as.struct_decl.fields[n->as.struct_decl.field_count++];
            f->name = strndup_own(fn.start, (size_t)fn.length);
            f->type = ft;
            f->offset = 0;
        }
        consume(c, TOK_RBRACE, "expected '}' after struct fields");
        match(c, TOK_SEMI);
        return n;
    }


    if (match(c, TOK_ENUM)) {
        Token name = c->current_token;
        consume(c, TOK_IDENT, "expected enum name");
        AstNode *n = node_new(AST_ENUM_DECL, name.line, name.col);
        n->as.enum_decl.name = strndup_own(name.start, (size_t)name.length);
        n->as.enum_decl.variants = NULL;
        n->as.enum_decl.variant_count = 0;

        consume(c, TOK_LBRACE, "expected '{' after enum name");
        int64_t next_val = 0;
        while (!check(c, TOK_RBRACE) && !is_at_end(c)) {
            Token vn = c->current_token;
            if (!check(c, TOK_IDENT)) {
                error_at(c, &c->current_token, "expected enum variant name");
                advance(c);
                continue;
            }
            consume(c, TOK_IDENT, "expected enum variant name");
            int64_t val = next_val;
            if (next_val < INT64_MAX) next_val++;
            if (match(c, TOK_EQ)) {
                int sign = 1;
                if (match(c, TOK_MINUS)) sign = -1;
                if (check(c, TOK_INT_LIT)) {
                    int64_t lit = c->current_token.as.int_val;
                    if (sign < 0) {
                        if (lit == INT64_MIN) {
                            error_at(c, &c->current_token, "enum value out of range");
                            val = 0;
                        } else val = -lit;
                    } else val = lit;
                    if (val < INT64_MAX) next_val = val + 1;
                    else next_val = INT64_MAX;
                    advance(c);
                } else {
                    error_at(c, &c->current_token, "expected integer after '=' in enum variant");
                    while (!check(c, TOK_COMMA) && !check(c, TOK_RBRACE) && !is_at_end(c))
                        advance(c);
                }
            }
            n->as.enum_decl.variants = xrealloc(n->as.enum_decl.variants,
                sizeof(EnumVariant) * (n->as.enum_decl.variant_count + 1));
            EnumVariant *v = &n->as.enum_decl.variants[n->as.enum_decl.variant_count++];
            v->name = strndup_own(vn.start, (size_t)vn.length);
            v->value = (int32_t)val; //enum values stay in int32 range for ABI

            if (val < (int64_t)INT32_MIN || val > (int64_t)INT32_MAX)
                error_at(c, &vn, "enum variant value does not fit in 32-bit int");
            match(c, TOK_COMMA);
        }
        consume(c, TOK_RBRACE, "expected '}' after enum variants");
        match(c, TOK_SEMI);
        return n;
    }

    if (match(c, TOK_EDIT)) {

        AstNode *target = parse_expression(c);
        consume(c, TOK_EQ, "expected '=' after edit");
        AstNode *value = parse_expression(c);
        consume(c, TOK_SEMI, "expected ';'");
        AstNode *n = node_new(AST_ASSIGN, target->line, target->col);
        n->as.assign.target = target;
        n->as.assign.value  = value;
        n->as.assign.op     = TOK_EQ;
        return n;
    }


    return parse_statement(c);
}


AstNode *parse_program(Compiler *c) {
    Compiler *prev = g_parse_c;
    g_parse_c = c;

    if (c && c->ast_arena.nblocks == 0 && c->ast_arena.blocks[0] == NULL)
        arena_init(&c->ast_arena);

    advance(c);

    AstNode **decls = NULL;
    int count = 0;

    while (!is_at_end(c)) {
        AstNode *d = parse_declaration(c);
        if (d) {
                        //top-level may only be declarations / imports / types / funcs
            int top_ok = 0;
            switch (d->kind) {
                case AST_FUNC_DECL: case AST_STRUCT_DECL: case AST_ENUM_DECL:
                case AST_VAR_DECL: case AST_CONST_DECL: case AST_IMPORT:
                case AST_EXPORT: case AST_TYPEDEF: case AST_MACRO_OVERRIDE:
                case AST_CAPABILITY_USE:
                    top_ok = 1; break;
                default: break;
            }
            if (!top_ok) {
                error_at_node(c, d,
                    "statement not allowed at top level (put it inside a function)");
                                //still keep node so recovery continues
            }
            decls = xrealloc(decls, sizeof(AstNode*) * (count + 1));
            decls[count++] = d;
        }
        if (c->error_count > 20) break;
    }


    AstNode *prog = node_new(AST_BLOCK, 1, 1);
    prog->as.block.stmts = decls;
    prog->as.block.stmt_count = count;
    c->ast_root = prog;
    g_parse_c = prev;
    return prog;
}

void free_ast(AstNode *node) {


    (void)node;
}

void compiler_free_ast(Compiler *c) {
    if (c) arena_reset(&c->ast_arena);
}
