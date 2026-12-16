//target.c
#include "../../include/cute/target.h"
#include <string.h>

int ncg_x86_encode(NcgBuf *b, const NcgInst *ins);

void ncg_target_init_x86_64(NcgTarget *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->kind = NCG_TARGET_X86_64;
    out->ptr_size = 8;
    out->stack_align = 16;
    out->call_arg_regs = 6;
    out->name = "x86_64";
    out->encode = ncg_x86_encode;
}

// legacy name used by older call sites that fill a struct by value
void ncg_target_x86_64_fill(NcgTarget *out) {
    ncg_target_init_x86_64(out);
}

const char *ncg_target_name(const NcgTarget *t) {
    if (!t) return "unknown";
    if (t->name) return t->name;
    if (t->kind == NCG_TARGET_X86_64) return "x86_64-sysv";
    return "unknown";
}

int ncg_target_is_x86_64(const NcgTarget *t) {
    return t && t->kind == NCG_TARGET_X86_64;
}
