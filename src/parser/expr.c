//expr.c
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

AstNode *parse_primary(Compiler *c) {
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
        if (parse_depth >= MAX_PARSE_DEPTH) {
            static int depth_reported;
            if (!depth_reported) {
                error_at(c, &c->previous_token, "expression nested too deeply");
                depth_reported = 1;
            }
            //consume until matching ')' or give up
            int bal = 1;
            while (!is_at_end(c) && bal > 0) {
                if (check(c, TOK_LPAREN)) bal++;
                else if (check(c, TOK_RPAREN)) bal--;
                if (bal > 0) advance(c);
            }
            if (check(c, TOK_RPAREN)) advance(c);
            return node_literal_int(0, c->previous_token.line, c->previous_token.col);
        }
        parse_depth++;
        AstNode *expr = parse_expression(c);
        parse_depth--;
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

AstNode *parse_postfix(Compiler *c) {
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

AstNode *parse_unary(Compiler *c) {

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

AstNode *parse_binary(Compiler *c, int min_prec);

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

AstNode *parse_binary(Compiler *c, int min_prec) {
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

AstNode *parse_assignment(Compiler *c) {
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

AstNode *parse_expression(Compiler *c) {
    return parse_assignment(c);
}
