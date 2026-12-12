//errors.c
#include <stdio.h>
#include <stdarg.h>
#include "../../include/cute/codegen.h"

void ncg_error(NcgContext *ctx, const char *fmt, ...) {
    fprintf(stderr, "ncg: error: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    if (ctx) ctx->error_count++;
}

void ncg_warn(NcgContext *ctx, const char *fmt, ...) {
    fprintf(stderr, "ncg: warning: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    if (ctx) ctx->warn_count++;
}

int ncg_had_error(const NcgContext *ctx) {
    return ctx && ctx->error_count > 0;
}

int ncg_error_count(const NcgContext *ctx) {
    return ctx ? ctx->error_count : 0;
}

int ncg_warn_count(const NcgContext *ctx) {
    return ctx ? ctx->warn_count : 0;
}
