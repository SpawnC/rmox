//encode.c
//
// AArch64 encoder stub. Returns -1 for every op until real encoding lands.
// Mid-end still lowers to NcgInst; only the target.encode hook is missing.
//
#include "../../../include/cute/machine.h"

int ncg_aarch64_encode(NcgBuf *b, const NcgInst *ins) {
    (void)b;
    (void)ins;
    return -1;
}
