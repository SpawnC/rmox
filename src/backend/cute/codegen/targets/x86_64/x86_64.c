//x86_64.c
#include "../../../include/cute/codegen.h"
#include <string.h>

void ncg_target_init_x86_64(NcgTarget *out);

typedef struct NcgX64Target {
    NcgTarget base;
    int has_sse2;
    int has_avx;
    int has_bmi2;
} NcgX64Target;

void ncg_x64_target_init(NcgX64Target *t) {
    if (!t) return;
    memset(t, 0, sizeof(*t));
    ncg_target_init_x86_64(&t->base);
    t->has_sse2 = 1;
    t->has_avx = 0;
    t->has_bmi2 = 0;
}

int ncg_x64_ptr_size(void) { return 8; }
int ncg_x64_stack_align(void) { return 16; }
int ncg_x64_has_sse2(const NcgX64Target *t) { return t ? t->has_sse2 : 1; }
int ncg_x64_has_avx(const NcgX64Target *t) { return t ? t->has_avx : 0; }
