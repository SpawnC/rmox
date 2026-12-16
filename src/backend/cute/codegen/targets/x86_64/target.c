//target.c
#include "../../../include/cute/target.h"

int ncg_x86_encode(NcgBuf *b, const NcgInst *ins);

static NcgTarget g_x86;

static void ensure(void) {
    if (!g_x86.encode)
        ncg_target_init_x86_64(&g_x86);
}

const NcgTarget *ncg_target_x86_64(void) {
    ensure();
    return &g_x86;
}
