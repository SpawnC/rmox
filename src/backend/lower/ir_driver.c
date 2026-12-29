//ir_driver.c
//module-level IR entry: two-pass layout then function lower.
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool ir_lower(Compiler *c, AstNode *program, IrModule *out) {
    mod_init(out);
    next_label_id = 1;
    rf_n = 0;
    locals_clear();
    fields_clear();
    arrays_clear();
    loop_sp = 0;
    defer_n = 0;
    enum_const_count = 0;
    if (!program) return false;
    user_prog = program;

    //two passes: layouts/enums first, then functions. order-independent
    //struct usage inside funcs no longer depends on source order.
    if (program->kind == AST_BLOCK) {
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_STRUCT_DECL || d->kind == AST_ENUM_DECL ||
                d->kind == AST_CONST_DECL || d->kind == AST_TYPEDEF)
                lower_stmt(c, out, NULL, d);
        }
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_FUNC_DECL)
                lower_stmt(c, out, NULL, d);
        }
    } else {
        lower_stmt(c, out, NULL, program);
    }

    if (c && (c->error_count > 0 || c->had_error))
        return false;
    return true;
}


bool ir_lower_program(Compiler *c, AstNode *program, IrModule *out);



bool ir_compile(Compiler *c, AstNode *program, const char *out_path) {
    IrModule mod;
    mod_init(&mod);
    next_label_id = 1;
    locals_clear();
    fields_clear();
    loop_sp = 0;

    if (!program) return false;

    enum_const_count = 0;

    if (program->kind == AST_BLOCK) {
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_STRUCT_DECL || d->kind == AST_ENUM_DECL)
                lower_stmt(c, &mod, NULL, d);
        }
        for (int i = 0; i < program->as.block.stmt_count; i++) {
            AstNode *d = program->as.block.stmts[i];
            if (!d) continue;
            if (d->kind == AST_FUNC_DECL)
                lower_stmt(c, &mod, NULL, d);
        }
    } else {
        lower_stmt(c, &mod, NULL, program);
    }

    ir_optimize_module(&mod);
    //codegen via ncg_compile_to_obj.
    (void)out_path;
    (void)c;
    ir_module_free(&mod);
    return true;
}
