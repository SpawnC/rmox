//lower_lvalue.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include "../../parser/internal.h"
#include <stdio.h>
#in                return 0;
            return is_pure(n->as.binary.left) && is_pure(n->as.binary.right);
        case AST_BINARY:
            return is_pure(n->as.binary.left) && is_pure(n->as.binary.right);
        default:
            return 0;
    }
}

//evaluate *slot once and point the tree at a temporary holding the value
static void hoist(Compiler *c, IrModule *m, IrFunc *f, AstNode **slot, LvalueSaves *s) {
    AstNode *n = *slot;
    if (is_pure(n) || s->count >= MAX_LVALUE_SAVES) return;
    int v = lower_expr(c, m, f, n);
    char name[32];
    snprintf(name, sizeof name, "$lv%d", new_label());
    int r = local_get(f, name);
    func_emit(f, IR_COPY, r, v, -1, 0, NULL);
    const char *pt = ptr_target_lookup(v);
    if (pt) ptr_target_bind(r, pt);
    AstNode *tmp = node_new(AST_IDENT, n->line, n->col);
    tmp->as.name = strndup_own(name, strlen(name));
    tmp->type = n->type;
    s->slot[s->count] = slot;
    s->old[s->count] = n;
    s->count++;
    *slot = tmp;
}

//walk an assignment target and hoist every part that has side effects
void lvalue_stabilize(Compiler *c, IrModule *m, IrFunc *f, AstNode *n, LvalueSaves *s) {
    if (!n) return;
    AstNode **obj = NULL;
    if (n->kind == AST_INDEX || n->kind == AST_MEMBER || n->kind == AST_DEREF)
        obj = &n->as.access.object;
    else if (n->kind == AST_UNARY && n->as.binary.op == TOK_STAR)
        obj = n->as.binary.left ? &n->as.binary.left : &n->as.binary.right;
    else
        return;
    AstNode *o = *obj;
    if (o && (o->kind == AST_INDEX || o->kind == AST_MEMBER || o->kind == AST_DEREF ||
              (o->kind == AST_UNARY && o->as.binary.op == TOK_STAR)))
        lvalue_stabilize(c, m, f, o, s);
    else
        hoist(c, m, f, obj, s);
    if (n->kind == AST_INDEX)
        hoist(c, m, f, &n->as.access.index, s);
}

//put the original nodes back: the same tree may be lowered again (defer)
void lvalue_restore(LvalueSaves *s) {
    while (s->count > 0) {
        s->count--;
        *s->slot[s->count] = s->old[s->count];
    }
}clude <string.h>

//true if evaluating the expression twice gives the same result with no side effects
static int is_pure(const AstNode *n) {
    if (!n) return 1;
    switch (n->kind) {
        case AST_INT_LIT:
        case AST_FLOAT_LIT:
        case AST_STRING_LIT:
        case AST_CHAR_LIT:
        case AST_BOOL_LIT:
        case AST_IDENT:
            return 1;
        case AST_INDEX:
            return is_pure(n->as.access.object) && is_pure(n->as.access.index);
        case AST_MEMBER:
        case AST_DEREF:
            return is_pure(n->as.access.object);
        case AST_UNARY:
            if (n->as.binary.op == TOK_INC || n->as.binary.op == TOK_DEC ||
                n->as.binary.op == TOK_BANG_BANG)
