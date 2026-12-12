//diagnostics.h
#ifndef NCG_DIAGNOSTICS_H
#define NCG_DIAGNOSTICS_H

#include <stdarg.h>

typedef struct NcgContext NcgContext;

void ncg_error(NcgContext *ctx, const char *fmt, ...);
void ncg_warn(NcgContext *ctx, const char *fmt, ...);
int ncg_had_error(const NcgContext *ctx);

#endif
