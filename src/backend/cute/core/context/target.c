//target.c
#include "../../include/cute/target.h"
#include <string.h>

void ncg_target_x86_64(NcgTarget *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->kind = NCG_TARGET_X86_64;
    out->ptr_size = 8;
    out->stack_align = 16;
    out->call_arg_regs = 6;
}

const char *ncg_target_name(const NcgTarget *t) {
    if (!t) return "unknown";
    if (t->kind == NCG_TARGET_X86_64) return "x86_64-sysv";
    return "unknown";
}

int ncg_target_is_x86_64(const NcgTarget *t) {
    return t && t->kind == NCG_TARGET_X86_64;
}
