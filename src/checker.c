//checker.c

//
// Role: light structural checks before full semantic analysis.
// Ensures a main function exists and walks the AST for basic shape errors.
//
#include "compiler.h"
static bool has_main = false;
static void check_node(Compiler *c, AstNode *node) {
    //
    // Recurse through the tree. Flag when we see a function named main.
    //
    if (!node) return;
    switch (node->kind) {
        case AST_FUNC_DECL:
            if (node->as.func.name && strcmp(node->as.func.name, "main") == 0) {
                has_main = true;
            }
            check_node(c, node->as.func.body);
            break;

        case AST_BLOCK:
            for (int i = 0; i < node->as.block.stmt_count; i++) {
                check_node(c, node->as.block.stmts[i]);
            }
            break;

        case AST_IF:
            check_node(c, node->as.if_stmt.cond);
            check_node(c, node->as.if_stmt.then_body);
            check_node(c, node->as.if_stmt.else_body);
            break;

        case AST_WHILE:
            check_node(c, node->as.while_stmt.cond);
            check_node(c, node->as.while_stmt.body);
            break;

        case AST_FOR:
            check_node(c, node->as.for_stmt.init);
            check_node(c, node->as.for_stmt.cond);
            check_node(c, node->as.for_stmt.step);
            check_node(c, node->as.for_stmt.body);
            break;

        case AST_FOR_IN:
            check_node(c, node->as.for_in.iterable);
            check_node(c, node->as.for_in.body);
            break;

        case AST_STRUCT_DECL:
        case AST_ENUM_DECL:
            break;

        case AST_VAR_DECL:
        case AST_CONST_DECL:
            if (node->as.var_decl.name) {
                const char *nm = node->as.var_decl.name;
                size_t nlen = strlen(nm);
                if (nlen == 4 &&
                    (nm[0] == 'n' || nm[0] == 'N') &&
                    (nm[1] == 'u' || nm[1] == 'U') &&
                    (nm[2] == 'l' || nm[2] == 'L') &&
                    (nm[3] == 'l' || nm[3] == 'L') &&
                    !(nm[0] == 'n' && nm[1] == 'u' && nm[2] == 'l' && nm[3] == 'l')) {
                    diag_moral(c, node, "r5",
                        "It's not 1972 anymore");
                    c->error_count++;
                    c->had_error = true;
                }
            }
            if (node->as.var_decl.init)
                check_node(c, node->as.var_decl.init);
            break;

        case AST_IDENT:
            if (node->as.name) {
                const char *nm = node->as.name;
                size_t nlen = strlen(nm);
                if (nlen == 4 &&
                    (nm[0] == 'n' || nm[0] == 'N') &&
                    (nm[1] == 'u' || nm[1] == 'U') &&
                    (nm[2] == 'l' || nm[2] == 'L') &&
                    (nm[3] == 'l' || nm[3] == 'L') &&
                    !(nm[0] == 'n' && nm[1] == 'u' && nm[2] == 'l' && nm[3] == 'l')) {
                    diag_moral(c, node, "r5",
                        "It's not 1972 anymore");
                    c->error_count++;
                    c->had_error = true;
                }
            }
            break;

        case AST_ASSIGN:
            check_node(c, node->as.assign.target);
            check_node(c, node->as.assign.value);
            break;

        case AST_CALL:
            check_node(c, node->as.call.callee);
            for (int i = 0; i < node->as.call.arg_count; i++)
                check_node(c, node->as.call.args[i]);
            break;

        case AST_BINARY:
        case AST_UNARY:
            check_node(c, node->as.binary.left);
            check_node(c, node->as.binary.right);
            break;

        case AST_RETURN:
            check_node(c, node->as.ret_expr);
            break;

        case AST_DEFER:
            check_node(c, node->as.defer_stmt);
            break;

        case AST_GOTO:
            diag_moral(c, node, "r5", "goto is allowed but frowned upon - ne.");
            break;

        case AST_LABEL:
            break;

        default:
            break;
    }
}

bool check_names(Compiler *c, AstNode *program) {
    has_main = false;
    check_node(c, program);

    if (!has_main) {
        Token t = {0};
        t.line = 1;
        t.col  = 1;
        error_at(c, &t, "missing main function");
        return false;
    }
    return c->error_count == 0;
}
