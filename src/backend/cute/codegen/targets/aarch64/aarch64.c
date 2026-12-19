//aarch64.c
//
// Target entry glue for AArch64.
//
#include "../../../include/cute/target.h"

const NcgTarget *ncg_target_aarch64(void);

const char *ncg_a64_target_name(void) {
    return "aarch64";
}

int ncg_a64_is_available(void) {
    return 1;
}
