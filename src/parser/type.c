//type.c
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../compiler.h"
#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

Type *parse_type(Compiler *c) {

    if (check(c, TOK_INT) || check(c, TOK_I8) || check(c, TOK_I16) || check(c, TOK_I32) || check(c, TOK_I64) ||
        check(c, TOK_U8) || check(c, TOK_U16) || check(c, TOK_U32) || check(c, TOK_U64) ||
        check(c, TOK_DOUBLE) || check(c, TOK_FLOAT) ||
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
