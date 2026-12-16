//asm_native.h
#ifndef NCG_ASM_NATIVE_H
#define NCG_ASM_NATIVE_H

#include "../../include/cute/machine.h"
#include "../../include/cute/ir_bridge.h"

//
// Parse a restricted Intel/NASM-ish line list into NcgInst stream.
// Returns 0 on success, -1 on unsupported syntax (message in err, size err_sz).
//
int ncg_inline_asm_lower(NcgLowerResult *out, const char *text, char *err, int err_sz);

#endif
