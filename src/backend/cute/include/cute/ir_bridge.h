//ir_bridge.h
#ifndef NCG_IR_BRIDGE_H
#define NCG_IR_BRIDGE_H

#include "codegen.h"
#include "object.h"
#include "../../../../compiler.h"
#include "../../../../ir.h"

typedef struct NcgStrRef {
    size_t inst_index;
    int str_id;
    char *bytes;
} NcgStrRef;

typedef struct NcgLowerResult {
    NcgInst *insts;
    int inst_count;
    int inst_cap;
    int max_label;
    int frame_slots;
    int error;
    NcgStrRef *str_refs;
    int str_ref_count;
    int str_ref_cap;
    int *vreg_map;
    int n_vregs;
    int spill_count;
    int callee_save_mask;
} NcgLowerResult;

void ncg_lower_result_init(NcgLowerResult *r);
void ncg_lower_result_free(NcgLowerResult *r);
int  ncg_lower_push(NcgLowerResult *r, NcgInst ins);

int ncg_lower_func(Compiler *c, const IrModule *mod, const IrFunc *fn, NcgLowerResult *out);
int ncg_lower_module_to_object(Compiler *c, const IrModule *mod, NcgObject *obj);

#endif
