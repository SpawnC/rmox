//regalloc.h
#ifndef NCG_REGALLOC_H
#define NCG_REGALLOC_H

#include "machine.h"
#include "target.h"
#include "ir_bridge.h"

//
// Linear-scan register allocator.
// Every vreg keeps a fixed stack home [fp - 8*(v+1)] so array
// elements stay contiguous. Phys regs are assigned to live ranges
// that fit; spilled ranges load/store through the home.
//
// vreg_map[v] >= 0  => allocated to that NcgReg
// vreg_map[v] <  -1 => spilled (home keyed by v)
//

typedef struct NcgLiveInterval {
    int vreg;
    int start; 
    int end;   
    int uses;
    int assigned; 
    int spilled;
} NcgLiveInterval;

typedef struct NcgRegAllocResult {
    int *vreg_map;
    int n_vregs;
    int spill_count;
    int assigned_count;
    NcgLiveInterval *intervals;
    int n_intervals;
} NcgRegAllocResult;

void ncg_ra_result_init(NcgRegAllocResult *r);
void ncg_ra_result_free(NcgRegAllocResult *r);

// Build intervals + linear scan. pool/n_pool from target callee-saved + temps.
int ncg_regalloc_run(const IrFunc *fn, const NcgReg *pool, int n_pool, NcgRegAllocResult *out);

#define NCG_MAX_CALL_ARGS 64

//collect the arg vregs of the call at fn->insts[idx], returns the arg count
int ncg_ir_call_args(const IrFunc *fn, int idx, int *arg_v);

// Convenience: fill pool from current target and run.
int ncg_regalloc_for_target(const IrFunc *fn, NcgRegAllocResult *out);

#endif
