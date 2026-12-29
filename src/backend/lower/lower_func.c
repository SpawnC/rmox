//lower_func.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void lower_func_decl(Compiler *c, IrModule *m, AstNode *node) {
    if (!node) return;
            //header-only prototype from .rmh: typecheck only, no ir
            if (!node->as.func.body) return;
            IrFunc *nf = mod_add_func(m, node->as.func.name ? node->as.func.name : "fn");
            nf->is_gc = node->as.func.is_gc;
            nf->is_gen = node->as.func.is_gen;
            nf->is_async = node->as.func.is_async;
            nf->ret_nfields = 0;
            nf->ret_type_name = NULL;
            if (node->as.func.return_type && node->as.func.return_type->kind == TYPE_STRUCT) {
                const char *tn = node->as.func.return_type->name;
                int ti = tn ? type_layout_find(tn) : -1;
                int nflds = 0;
                if (ti >= 0) nflds = tl_nfields[ti];
                else if (node->as.func.return_type->field_count > 0)
                    nflds = node->as.func.return_type->field_count;
                if (nflds <= 0 && tn) nflds = 2;
                if (nflds > MAX_TYPE_FIELDS) nflds = MAX_TYPE_FIELDS;
                nf->ret_nfields = nflds;
                nf->ret_type_name = tn ? strndup_own(tn, strlen(tn)) : NULL;
                rf_register(node->as.func.name, nflds);
            }
            locals_clear();
            fields_clear();
            arrays_clear();
            loop_sp = 0;
            defer_n = 0;

            cur_ret_type = node->as.func.return_type;

            int abi_n = 0;
            int np = node->as.func.param_count;
            int *slot0 = xmalloc(sizeof(int) * (size_t)(np > 0 ? np : 1));
            int *width = xmalloc(sizeof(int) * (size_t)(np > 0 ? np : 1));
            for (int i = 0; i < np; i++) {
                const char *pname = node->as.func.param_names[i];
                Type *pt = node->as.func.param_types ? node->as.func.param_types[i] : NULL;
                width[i] = 0;
                if (pt && pt->kind == TYPE_ARRAY && pt->array_size > 0)
                    width[i] = pt->array_size > 4096 ? 4096 : pt->array_size;
                else if (pt && pt->kind == TYPE_STRUCT && pt->name) {
                    int ti = type_layout_find(pt->name);
                    if (ti >= 0) width[i] = tl_nfields[ti];
                }
                if (width[i] > 0) {
                    slot0[i] = new_vreg(nf);
                    for (int j = 1; j < width[i]; j++)
                        (void)new_vreg(nf);
                    abi_n += width[i];
                } else {
                    slot0[i] = local_get(nf, pname);
                    abi_n++;
                }
            }
            for (int i = 0; i < np; i++) {
                const char *pname = node->as.func.param_names[i];
                Type *pt = node->as.func.param_types[i];
                if (width[i] <= 0) continue;
                if (pt->kind == TYPE_ARRAY) {
                    int base = 0, alen = 0;
                    array_bind(nf, pname, width[i]);
                    if (array_find(pname, &base, &alen))
                        for (int j = 0; j < alen; j++)
                            func_emit(nf, IR_COPY, base - j, slot0[i] + j, -1, 0, NULL);
                } else {
                    int ti = type_layout_find(pt->name);
                    ensure_struct_fields(nf, pname, pt->name);
                    for (int j = 0; j < width[i]; j++)
                        func_emit(nf, IR_COPY, field_lookup(pname, tl_fields[ti][j]),
                                  slot0[i] + j, -1, 0, NULL);
                }
            }
            free(slot0);
            free(width);
            nf->n_params = abi_n;
            lower_stmt(c, m, nf, node->as.func.body);

            lower_defers_from(c, m, nf, 0);
            defer_n = 0;
            {
                int need_ret = 1;
                if (nf->inst_count > 0) {
                    IrOp last = nf->insts[nf->inst_count - 1].op;
                    if (last == IR_RET || last == IR_YIELD)
                        need_ret = 0;
                }
                if (need_ret)
                    func_emit(nf, IR_RET, -1, -1, -1, 0, NULL);
            }
            locals_clear();
            fields_clear();
            arrays_clear();
        }
