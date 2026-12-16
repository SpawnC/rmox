//target_dispatch.c
#include "../../include/cute/target.h"

static const NcgTarget *g_target;

void ncg_target_set(const NcgTarget *t) {
    g_target = t;
}

const NcgTarget *ncg_target_current(void) {
    if (!g_target)
        g_target = ncg_target_x86_64();
    return g_target;
}

int ncg_encode(NcgBuf *buf, const NcgInst *ins) {
    const NcgTarget *t = ncg_target_current();
    if (!t || !t->encode) return -1;
    return t->encode(buf, ins);
}
