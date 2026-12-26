//ncg_native.c

//role: -native driver entry.
//lowers the shared IR module into an ELF relocatable object via ncg_.
#include "../compiler.h"
#include "../ir.h"
#include "ir_bridge.h"
void ir_optimize_module(IrModule *mod);
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

bool ncg_compile_to_obj(Compiler *c, AstNode *program, const char *obj_path) {
    //pipeline: AST -> shared IR -> optional opt -> ELF object via lower/encode.
    IrModule mod;
    memset(&mod, 0, sizeof(mod));
    if (!ir_lower(c, program, &mod)) {
        fprintf(stderr, "rmoxc: ir lowering failed\n");
        ir_module_free(&mod);
        return false;
    }
    if (c->error_count > 0) {
        fprintf(stderr, "rmoxc: ir lowering reported %d error(s)\n", c->error_count);
        ir_module_free(&mod);
        return false;
    }
    ir_optimize_module(&mod);
    NcgObject obj;
    if (ncg_lower_module_to_object(c, &mod, &obj) != 0) {
        fprintf(stderr, "rmoxc: -native: IR lowering to machine code failed\n");
        ncg_object_free(&obj);
        ir_module_free(&mod);
        return false;
    }
    if (ncg_object_write_elf(&obj, obj_path) != 0) {
        fprintf(stderr, "rmoxc: -native: failed to write object %s\n", obj_path);
        ncg_object_free(&obj);
        ir_module_free(&mod);
        return false;
    }
    ncg_object_free(&obj);
    ir_module_free(&mod);
    return true;
}
