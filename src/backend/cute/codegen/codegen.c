#include "../include/cute/target.h"
//codegen.c
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "../include/cute/codegen.h"

//instruction stream passes before encode
int ncg_peep_run(NcgInst *insts, int n);
int ncg_constfold_run(NcgInst *insts, int n);
int ncg_dce_run(NcgInst *insts, int n);


static int is_branch(NcgOpcode op) {
    switch (op) {
        case NCG_OP_JMP_REL: case NCG_OP_CALL_REL:
        case NCG_OP_JZ_REL: case NCG_OP_JNZ_REL:
        case NCG_OP_JE_REL: case NCG_OP_JNE_REL:
        case NCG_OP_JB_REL: case NCG_OP_JBE_REL:
        case NCG_OP_JA_REL: case NCG_OP_JAE_REL:
        case NCG_OP_JP_REL: case NCG_OP_JNP_REL:
        case NCG_OP_JL_REL: case NCG_OP_JLE_REL:
        case NCG_OP_JG_REL: case NCG_OP_JGE_REL:
            return 1;
        default:
            return 0;
    }
}

static int max_label_id(const NcgInst *insts, int n) {
    int m = -1;
    for (int i = 0; i < n; i++) {
        if (insts[i].op == NCG_OP_LABEL && insts[i].label_id > m)
            m = insts[i].label_id;
        if (is_branch(insts[i].op) && insts[i].label_id > m)
            m = insts[i].label_id;
    }
    return m;
}

int ncg_codegen_emit_buf(NcgContext *ctx, const NcgInst *insts, int ninsts,
                          NcgBuf *out, NcgPatchList *patches, NcgExtList *exts,
                          size_t **label_offs_out, int *nlabels_out) {
    if (!ctx || !insts || !out) return -1;
    ncg_buf_clear(out);
    if (patches) ncg_patches_init(patches);
    if (exts) ncg_ext_init(exts);

    //work on a mutable copy so callers keep original IR-lowered insts
    NcgInst *work = (NcgInst *)malloc(sizeof(NcgInst) * (size_t)(ninsts > 0 ? ninsts : 1));
    if (!work) return -1;
    for (int i = 0; i < ninsts; i++) work[i] = insts[i];
    int wn = ninsts;
    wn = ncg_constfold_run(work, wn);
    wn = ncg_peep_run(work, wn);
    wn = ncg_dce_run(work, wn);
    insts = work;
    ninsts = wn;

    int max_lab = max_label_id(insts, ninsts);
    int nlabels = max_lab + 1;
    if (nlabels < 1) nlabels = 1;
    size_t *label_offs = (size_t *)calloc((size_t)nlabels, sizeof(size_t));
    if (!label_offs) return -1;
    for (int i = 0; i < nlabels; i++) label_offs[i] = (size_t)-1;

    
    for (int i = 0; i < ninsts; i++) {
        const NcgInst *in = &insts[i];
        if (in->op == NCG_OP_LABEL) {
            if (in->label_id >= 0 && in->label_id < nlabels)
                label_offs[in->label_id] = out->len;
            continue;
        }
        size_t before = out->len;
        if (ncg_encode(out, in) < 0) {
            ncg_error(ctx, "encode failed at inst %d op=%d", i, (int)in->op);
            free(label_offs);
            free(work);
            return -1;
        }
        if (out->len > before) {
            size_t from = out->len;
            int is_a64 = ncg_target_is_aarch64(ncg_target_current());
            if (in->op == NCG_OP_CALL_REL && in->sym && exts) {
                // last 4 bytes = BL/CALL site
                size_t at = out->len - 4;
                ncg_ext_add_kind(exts, at, from, in->sym, is_a64 ? 1 : 0);
            } else if (in->op == NCG_OP_LEA_RIP && in->sym && exts) {
                if (is_a64 && out->len >= before + 8) {
                    // ADRP at before, ADD lo12 at before+4
                    ncg_ext_add_kind(exts, before, from, in->sym, 3);
                    ncg_ext_add_kind(exts, before + 4, from, in->sym, 4);
                } else {
                    size_t at = out->len - 4;
                    ncg_ext_add_kind(exts, at, from, in->sym, 5);
                }
            } else if (patches && is_branch(in->op) && in->label_id >= 0) {
                size_t at = out->len - 4;
                ncg_patches_add(patches, at, in->label_id, from);
            }
            (void)before;
        }
    }

    if (patches && ncg_patches_apply(out, patches, label_offs, nlabels) != 0) {
        ncg_error(ctx, "patch failed");
        free(label_offs);
        free(work);
        return -1;
    }

    free(work);
    if (label_offs_out) *label_offs_out = label_offs;
    else free(label_offs);
    if (nlabels_out) *nlabels_out = nlabels;
    return 0;
}

int ncg_codegen_emit(NcgContext *ctx, NcgModule *mod) {
    (void)mod;
    if (!ctx) return -1;
    ncg_error(ctx, "ncg_codegen_emit(module): IR module bridge not wired yet; use ncg_codegen_emit_buf");
    return -1;
}
