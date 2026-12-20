//ir.c
//Role: shared intermediate representation module management.

#include "../compiler.h"
#include "../ir.h"
#include "priv.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void mod_init(IrModule *m) {
    memset(m, 0, sizeof(*m));
}

int mod_string(IrModule *m, const char *s) {
    if (!s) {
        s = "";
    }

    for (int i = 0; i < m->string_count; i++) {
        if (strcmp(m->strings[i], s) == 0) {
            return i;
        }
    }

    m->strings = xrealloc(
        m->strings,
        sizeof(char *) * (size_t)(m->string_count + 1)
    );

    m->strings[m->string_count] = strndup_own(s, strlen(s));

    return m->string_count++;
}

IrFunc *mod_add_func(IrModule *m, const char *name) {
    m->funcs = xrealloc(
        m->funcs,
        sizeof(IrFunc) * (size_t)(m->func_count + 1)
    );

    IrFunc *f = &m->funcs[m->func_count++];

    memset(f, 0, sizeof(*f));

    f->name = strndup_own(name, strlen(name));

    return f;
}

void func_emit(
    IrFunc *f,
    IrOp op,
    int dst,
    int a,
    int b,
    int64_t imm,
    const char *name
) {
    if (f->inst_count >= f->inst_cap) {
        f->inst_cap = f->inst_cap ? f->inst_cap * 2 : 64;
        f->insts = xrealloc(
            f->insts,
            sizeof(IrInst) * (size_t)f->inst_cap
        );
    }

    IrInst *in = &f->insts[f->inst_count++];

    memset(in, 0, sizeof(*in));

    in->op = op;
    in->dst = dst;
    in->a = a;
    in->b = b;
    in->imm = imm;
    in->name = name ? strndup_own(name, strlen(name)) : NULL;
}

int new_vreg(IrFunc *f) {
    return f->n_vregs++;
}

void ir_module_free(IrModule *mod) {
    if (!mod) {
        return;
    }

    for (int i = 0; i < mod->func_count; i++) {
        IrFunc *f = &mod->funcs[i];

        free(f->name);
        free(f->yield_labels);

        for (int j = 0; j < f->inst_count; j++) {
            free(f->insts[j].name);
        }

        free(f->insts);
        free(f->param_names);
        free(f->ret_type_name);
    }

    free(mod->funcs);

    for (int i = 0; i < mod->string_count; i++) {
        free(mod->strings[i]);
    }

    free(mod->strings);

    memset(mod, 0, sizeof(*mod));
}
