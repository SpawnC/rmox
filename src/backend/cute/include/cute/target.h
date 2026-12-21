//target.h
#ifndef NCG_TARGET_H
#define NCG_TARGET_H

#include "machine.h"
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NCG_TARGET_X86_64 = 0,
    NCG_TARGET_AARCH64 = 1
} NcgTargetKind;

typedef struct NcgTarget {
    NcgTargetKind kind;
    int ptr_size;
    int stack_align;
    int call_arg_regs;
    int phys_reg_count;
    const char *name;
    int (*encode)(NcgBuf *buf, const NcgInst *ins);
    const char *(*reg_name)(int phys);
    //
    // ABI / scratch roles — lowering uses these, not hard-coded RAX/RBP.
    //
    NcgReg r_ret;
    NcgReg r_scratch0;
    NcgReg r_scratch1;
    NcgReg r_fp;
    NcgReg r_sp;
    NcgReg r_arg[8];
    NcgReg r_ret_hi;       // second return reg (RDX / x1)
    NcgReg r_callee[12];   // callee-saved to preserve across calls
    int n_callee;
    NcgReg r_ra_pool[16];  // regs safe for linear-scan assignment
    int n_ra_pool;
} NcgTarget;

void ncg_target_init_x86_64(NcgTarget *out);
void ncg_target_init_aarch64(NcgTarget *out);

const NcgTarget *ncg_target_x86_64(void);
const NcgTarget *ncg_target_aarch64(void);
const NcgTarget *ncg_target_current(void);
void ncg_target_set(const NcgTarget *t);

const char *ncg_target_name(const NcgTarget *t);
int ncg_target_is_x86_64(const NcgTarget *t);
int ncg_target_is_aarch64(const NcgTarget *t);
int ncg_current_is_aarch64(void);
int ncg_current_is_x86_64(void);

int ncg_encode(NcgBuf *buf, const NcgInst *ins);

#endif
