//codegen.h
#ifndef NCG_CODEGEN_H
#define NCG_CODEGEN_H

#include "target.h"
#include "object.h"
#include "diagnostics.h"
#include "machine.h"

typedef struct NcgContext {
    NcgTarget target;
    int error_count;
    int warn_count;
    int verbose;
} NcgContext;

typedef struct NcgModule NcgModule;

void ncg_context_init(NcgContext *ctx);
void ncg_context_free(NcgContext *ctx);

int ncg_codegen_init(NcgContext *ctx);
int ncg_codegen_emit_buf(NcgContext *ctx, const NcgInst *insts, int ninsts, NcgBuf *out, NcgPatchList *patches, NcgExtList *exts, size_t **label_offs_out, int *nlabels_out);
int ncg_codegen_emit(NcgContext *ctx, NcgModule *mod);
void ncg_codegen_free(NcgContext *ctx);


NcgReg ncg_sysv_arg_reg(int index);
int ncg_sysv_arg_reg_count(void);

#endif
