//stmt.c
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

AstNode *parse_block(Compiler *c) {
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

AstNode *parse_if(Compiler *c) {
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

AstNode *parse_while(Compiler *c) {
    AstNode *n = node_new(AST_WHILE, previous(c).line, previous(c).col);
    consume(c, TOK_LPAREN, "expected '(' after while");
    n->as.while_stmt.cond = parse_expression(c);
    consume(c, TOK_RPAREN, "expected ')' after condition");
    n->as.while_stmt.body = parse_statement(c);
    return n;
}

AstNode *parse_for(Compiler *c) {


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

AstNode *parse_return(Compiler *c) {
    AstNode *n = node_new(AST_RETURN, previous(c).line, previous(c).col);
    if (!check(c, TOK_SEMI)) {
        n->as.ret_expr = parse_expression(c);
    }
    consume(c, TOK_SEMI, "expected ';' after return");
    return n;
}

AstNode *parse_switch(Compiler *c) {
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

AstNode *parse_statement(Compiler *c) {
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
            //capture raw text between braces for inline asm.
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
