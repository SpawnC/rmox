//target.c
//x86_64 target singleton.
#include "../../../include/cute/target.h"

int ncg_x86_encode(NcgBuf *b, const NcgInst *ins);

static NcgTarget g_x86;

const NcgTarget *ncg_target_x86_64(void) {
    if (!g_x86.encode) {
        ncg_target_init_x86_64(&g_x86);
        g_x86.encode = ncg_x86_encode;
    }
    return &g_x86;
}

void ncg_target_select_x86_64(void) {
    ncg_target_set(ncg_target_x86_64());
}
