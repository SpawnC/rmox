//decl.c
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

AstNode *parse_var_decl(Compiler *c, bool is_const, bool is_static) {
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

AstNode *parse_func(Compiler *c) {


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

AstNode *parse_declaration(Compiler *c) {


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
    parse_depth = 0;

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
