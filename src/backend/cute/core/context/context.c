//context.c
#include "../../include/cute/codegen.h"
#include <string.h>

void ncg_context_init(NcgContext *ctx) {
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ncg_target_init_x86_64(&ctx->target);
    ctx->error_count = 0;
    ctx->warn_count = 0;
    ctx->verbose = 0;
}

void ncg_context_free(NcgContext *ctx) {
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
}

int ncg_codegen_init(NcgContext *ctx) {
    ncg_context_init(ctx);
    return 0;
}

void ncg_codegen_free(NcgContext *ctx) {
    ncg_context_free(ctx);
}

void ncg_context_set_verbose(NcgContext *ctx, int v) {
    if (ctx) ctx->verbose = v ? 1 : 0;
}
