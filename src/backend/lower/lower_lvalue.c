//lower_lvalue.c
//stabilize impure address subexpressions so compound assign and ++/--
//evaluate each side effect once.
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_pure(AstNode *n) {
    if (!n) return 1;
    switch (n->kind) {
        case AST_INT_LIT:
        case AST_FLOAT_LIT:
        case AST_CHAR_LIT:
        case AST_BOOL_LIT:
        case AST_STRING_LIT:
        case AST_NULL:
        case AST_IDENT:
            return 1;
        case AST_MEMBER:
            return is_pure(n->as.access.object);
        case AST_INDEX:
            return is_pure(n->as.access.object) && is_pure(n->as.access.index);
        case AST_UNARY:
            //address-of of a pure lvalue is pure; *p is pure if p is pure
            if (n->as.binary.op == TOK_AMP || n->as.binary.op == TOK_STAR)
                return is_pure(n->as.binary.right ? n->as.binary.right : n->as.binary.left);
            return 0;
        case AST_BINARY:
            return is_pure(n->as.binary.left) && is_pure(n->as.binary.right);
        default:
            return 0;
    }
}

//evaluate *slot once and rewrite the tree to a temp holding that value
static void hoist(Compiler *c, IrModule *m, IrFunc *f, AstNode **slot, LvalueSaves *s) {
    AstNode *n = *slot;
    if (!n || is_pure(n) || s->count >= MAX_LVALUE_SAVES) return;
    int v = lower_expr(c, m, f, n);
    char name[32];
    snprintf(name, sizeof name, "$lv%d", new_label());
    int r = local_get(f, name);
    func_emit(f, IR_COPY, r, v, -1, 0, NULL);
    const char *pt = ptr_target_lookup(v);
    if (pt) ptr_target_bind(r, pt);
    AstNode *tmp = xmalloc(sizeof(AstNode));
    memset(tmp, 0, sizeof(AstNode));
    tmp->kind = AST_IDENT;
    tmp->line = n->line;
    tmp->col = n->col;
    tmp->as.name = strndup_own(name, strlen(name));
    tmp->type = n->type;
    s->slot[s->count] = slot;
    s->old[s->count] = n;
    s->count++;
    *slot = tmp;
}

void lvalue_stabilize(Compiler *c, IrModule *m, IrFunc *f, AstNode *n, LvalueSaves *s) {
    if (!n || !s) return;
    if (n->kind == AST_INDEX) {
        hoist(c, m, f, &n->as.access.object, s);
        hoist(c, m, f, &n->as.access.index, s);
        return;
    }
    if (n->kind == AST_MEMBER) {
        hoist(c, m, f, &n->as.access.object, s);
        return;
    }
    if (n->kind == AST_UNARY && n->as.binary.op == TOK_STAR) {
        AstNode **op = n->as.binary.right ? &n->as.binary.right : &n->as.binary.left;
        hoist(c, m, f, op, s);
        return;
    }
}

void lvalue_restore(LvalueSaves *s) {
    if (!s) return;
    for (int i = s->count - 1; i >= 0; i--) {
        if (s->slot[i]) *s->slot[i] = s->old[i];
    }
    s->count = 0;
}

