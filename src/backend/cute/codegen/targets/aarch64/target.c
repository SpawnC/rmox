//target.c
#include "../../../include/cute/target.h"

int ncg_aarch64_encode(NcgBuf *b, const NcgInst *ins);

static const char *a64_reg_name(int phys) {
    static const char *names[] = {
        "x0","x1","x2","x3","x4","x5","x6","x7",
        "x8","x9","x10","x11","x12","x13","x14","x15",
        "x16","x17","x18","x19","x20","x21","x22","x23",
        "x24","x25","x26","x27","x28","x29","x30","sp"
    };
    if (phys < 0 || phys >= 32) return "?";
    return names[phys];
}

static NcgTarget g_a64;

const NcgTarget *ncg_target_aarch64(void) {
    if (!g_a64.encode) {
        ncg_target_init_aarch64(&g_a64);
        g_a64.encode = ncg_aarch64_encode;
        g_a64.reg_name = a64_reg_name;
    }
    return &g_a64;
}

void ncg_target_select_aarch64(void) {
    ncg_target_set(ncg_target_aarch64());
}
