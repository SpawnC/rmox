//warnings.c
#include <stdio.h>
#include <stdarg.h>
#include "../../include/cute/codegen.h"

void ncg_note(NcgContext *ctx, const char *fmt, ...) {
    fprintf(stderr, "ncg: note: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    (void)ctx;
}

void ncg_verbose(NcgContext *ctx, const char *fmt, ...) {
    if (!ctx || !ctx->verbose) return;
    fprintf(stderr, "ncg: ");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}
