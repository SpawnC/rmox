//registers.c
//
// AArch64 phys-reg notes for a future regalloc map.
// NcgReg ids in machine.h are still x86-shaped; mapping table will sit here.
//
#include "../../../include/cute/machine.h"

int ncg_a64_arg_reg_count(void) { return 8; }
int ncg_a64_ptr_bits(void) { return 64; }
