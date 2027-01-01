//lower_priv.h
//shared helpers for lowering (frame, vreg, call, cmp).
#ifndef RMOX_LOWER_PRIV_H
#define RMOX_LOWER_PRIV_H

#include <stdint.h>
#include <string.h>
#include "../../include/cute/machine.h"
#include "../../include/cute/ir_bridge.h"
#include "../../include/cute/target.h"
#include "../../include/cute/regalloc.h"
#include "asm_native.h"

NcgReg tr_ret(void);
NcgReg tr_s0(void);
NcgReg tr_s1(void);
NcgReg tr_fp(void);
NcgReg tr_sp(void);
NcgReg tr_arg(int i);
NcgReg tr_ret_hi(void);
int tr_callee_n(void);
NcgReg tr_callee(int i);

int32_t vreg_home(int vreg);
int32_t spill_disp(NcgLowerResult *r, int spill_idx);
int vreg_is_reg(NcgLowerResult *r, int v);
NcgReg vreg_reg(NcgLowerResult *r, int v);
int vreg_spill(NcgLowerResult *r, int v);
void emit_load_vreg(NcgLowerResult *r, NcgReg dest, int vreg);
void emit_store_vreg(NcgLowerResult *r, int vreg, NcgReg src);
int ncg_regalloc(NcgLowerResult *r, const IrFunc *fn);
void emit_epilogue(NcgLowerResult *r);
void emit_call(NcgLowerResult *r, const IrFunc *fn, int idx);
void emit_binop_rr(NcgLowerResult *r, NcgOpcode op, int dst, int a, int b);
void emit_unop(NcgLowerResult *r, NcgOpcode op, int dst, int a);
void emit_cmp_set(NcgLowerResult *r, int dst, int a, int b, uint8_t setcc);
int map_ir_label(const IrFunc *fn, int ir_label, int *map, int mapn);
char *ncg_unescape(const char *s);

int lower_ir_mem(Compiler *c, const IrModule *mod, const IrFunc *fn, NcgLowerResult *out,
                 const IrInst *in, int inst_idx, int *label_map, int label_map_n);
int lower_ir_float(NcgLowerResult *out, const IrInst *in);

#endif
