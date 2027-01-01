//opt.c
//role: IR-level optimisations.
//constant folding and simple peephole patterns on IrInst lists.
#include "../compiler.h"
#include "../ir.h"
#include "priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <ctype.h>

static int safe_add(int64_t a, int64_t b, int64_t *out) {
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b)) return 0;
    *out = a + b; return 1;
}
static int safe_sub(int64_t a, int64_t b, int64_t *out) {
    if ((b > 0 && a < INT64_MIN + b) || (b < 0 && a > INT64_MAX + b)) return 0;
    *out = a - b; return 1;
}
static int safe_mul(int64_t a, int64_t b, int64_t *out) {
    if (a == 0 || b == 0) { *out = 0; return 1; }
    if (a == -1 && b == INT64_MIN) return 0;
    if (b == -1 && a == INT64_MIN) return 0;
    if (a > 0) {
        if (b > 0) { if (a > INT64_MAX / b) return 0; }
        else { if (b < INT64_MIN / a) return 0; }
    } else {
        if (b > 0) { if (a < INT64_MIN / b) return 0; }
        else { if (a != 0 && b < INT64_MAX / a) return 0; }
    }
    *out = a * b; return 1;
}
static int ir_fold_binary(IrOp op, int64_t a, int64_t b, int64_t *out, int un) {
    switch (op) {
        case IR_ADD: return safe_add(a, b, out);
        case IR_SUB: return safe_sub(a, b, out);
        case IR_MUL: return safe_mul(a, b, out);
        case IR_DIV:
            if (b == 0) return 0;
            if (un) { *out = (int64_t)((uint64_t)a / (uint64_t)b); return 1; }
            if (a == INT64_MIN && b == -1) { *out = INT64_MIN; return 1; }
            *out = a / b; return 1;
        case IR_MOD:
            if (b == 0) return 0;
            if (un) { *out = (int64_t)((uint64_t)a % (uint64_t)b); return 1; }
            if (a == INT64_MIN && b == -1) { *out = 0; return 1; }
            *out = a % b; return 1;
        case IR_BAND: *out = a & b; return 1;
        case IR_BOR:  *out = a | b; return 1;
        case IR_BXOR: *out = a ^ b; return 1;
        case IR_SHL:
            if (b < 0 || b >= 64) return 0;
            *out = (int64_t)((uint64_t)a << (unsigned)b);
            return 1;
        case IR_SHR:
            if (b < 0 || b >= 64) return 0;
            if (un) *out = (int64_t)((uint64_t)a >> (unsigned)b);
            else *out = a >> b;
            return 1;
        case IR_CMPEQ: *out = (a == b); return 1;
        case IR_CMPNE: *out = (a != b); return 1;
        case IR_CMPLT:
            *out = un ? ((uint64_t)a < (uint64_t)b) : (a < b); return 1;
        case IR_CMPLE:
            *out = un ? ((uint64_t)a <= (uint64_t)b) : (a <= b); return 1;
        case IR_CMPGT:
            *out = un ? ((uint64_t)a > (uint64_t)b) : (a > b); return 1;
        case IR_CMPGE:
            *out = un ? ((uint64_t)a >= (uint64_t)b) : (a >= b); return 1;
        case IR_AND:   *out = (a && b) ? 1 : 0; return 1;
        case IR_OR:    *out = (a || b) ? 1 : 0; return 1;
        default: return 0;
    }
}

static void ir_copy_to_src(IrInst *in, int src) {
    in->op = IR_COPY;
    in->a = src;
    in->b = -1;
    in->imm = 0;
}

static void ir_to_imm(IrInst *in, int64_t v) {
    in->op = IR_IMM;
    in->imm = v;
    in->a = -1;
    in->b = -1;
}

static int ir_opt_pass(IrFunc *f) {
    if (!f || f->inst_count <= 0) return 0;
    int nv = f->n_vregs;
    if (nv < 1) nv = 1;
    int changed = 0;

    int64_t *kval = (int64_t *)xmalloc(sizeof(int64_t) * (size_t)nv);
    unsigned char *known = (unsigned char *)xmalloc((size_t)nv);
    memset(known, 0, (size_t)nv);

#define KILL_ALL() memset(known, 0, (size_t)nv)
#define KILL(v) do { if ((v) >= 0 && (v) < nv) known[(v)] = 0; } while (0)
#define SET(v, val) do { \
        if ((v) >= 0 && (v) < nv) { kval[(v)] = (int64_t)(val); known[(v)] = 1; } \
    } while (0)
#define IS_KNOWN(v) ((v) >= 0 && (v) < nv && known[(v)])

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];

        switch (in->op) {
            case IR_LABEL:
                KILL_ALL();
                break;

            //calls and stores may write any local through a pointer
            case IR_CALL:
            case IR_CALL_INDIRECT:
            case IR_YIELD:
            case IR_STORE:
                KILL_ALL();
                break;

            case IR_IMM:
                SET(in->dst, in->imm);
                break;

            case IR_COPY:
                if (IS_KNOWN(in->a)) {
                    int64_t v = kval[in->a];
                    ir_to_imm(in, v);
                    SET(in->dst, v);
                    changed = 1;
                } else if (in->dst == in->a) {
                    in->op = IR_NOP;
                    changed = 1;
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_NEG:
                if (IS_KNOWN(in->a)) {
                    if (kval[in->a] == INT64_MIN) {
                        //leave as NEG of IMM to avoid UB

                        KILL(in->dst);
                    } else {
                        ir_to_imm(in, -kval[in->a]);
                        SET(in->dst, in->imm);
                        changed = 1;
                    }
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_NOT:
                if (IS_KNOWN(in->a)) {
                    ir_to_imm(in, kval[in->a] ? 0 : 1);
                    SET(in->dst, in->imm);
                    changed = 1;
                } else {
                    KILL(in->dst);
                }
                break;

            case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR:
            case IR_CMPEQ: case IR_CMPNE:
            case IR_CMPLT: case IR_CMPLE: case IR_CMPGT: case IR_CMPGE:
            case IR_AND: case IR_OR: {
                int ka = IS_KNOWN(in->a);
                int kb = IS_KNOWN(in->b);

                if (ka && kb) {
                    int64_t r;
                    if (ir_fold_binary(in->op, kval[in->a], kval[in->b], &r, (int)in->imm)) {
                        ir_to_imm(in, r);
                        SET(in->dst, r);
                        changed = 1;
                        break;
                    }
                }


                if (in->a == in->b && in->a >= 0) {
                    if (in->op == IR_SUB || in->op == IR_CMPNE || in->op == IR_CMPLT || in->op == IR_CMPGT) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPEQ || in->op == IR_CMPLE || in->op == IR_CMPGE) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND || in->op == IR_OR) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]);
                        else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                }

                if (kb) {
                    int64_t b = kval[in->b];
                    if ((in->op == IR_ADD || in->op == IR_SUB || in->op == IR_OR) && b == 0) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && (b == 1 || b == -1)) {
                        if (b == 1) {
                            ir_copy_to_src(in, in->a);
                            if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        } else {

                            in->op = IR_NEG;
                            in->b = -1;
                            if (ka) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        }
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && b == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if ((in->op == IR_DIV || in->op == IR_MOD) && b == 1) {
                        if (in->op == IR_DIV) {
                            ir_copy_to_src(in, in->a);
                            if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        } else {
                            ir_to_imm(in, 0);
                            SET(in->dst, 0);
                        }
                        changed = 1;
                        break;
                    }
                    if ((in->op == IR_SHL || in->op == IR_SHR) && b == 0) {
                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && b == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && b != 0) {

                        ir_copy_to_src(in, in->a);
                        if (ka) SET(in->dst, kval[in->a] ? 1 : 0); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_OR && b != 0) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPEQ && ka) {
                        ir_to_imm(in, (kval[in->a] == b) ? 1 : 0);
                        SET(in->dst, in->imm);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_CMPNE && ka) {
                        ir_to_imm(in, (kval[in->a] != b) ? 1 : 0);
                        SET(in->dst, in->imm);
                        changed = 1;
                        break;
                    }
                }

                if (ka) {
                    int64_t a = kval[in->a];
                    if ((in->op == IR_ADD || in->op == IR_OR) && a == 0) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == 1) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_MUL && a == -1) {
                        in->op = IR_NEG;
                        in->a = in->b;
                        in->b = -1;
                        if (kb) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && a == 0) {
                        ir_to_imm(in, 0);
                        SET(in->dst, 0);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_AND && a != 0) {
                        ir_copy_to_src(in, in->b);
                        if (kb) SET(in->dst, kval[in->b] ? 1 : 0); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_OR && a != 0) {
                        ir_to_imm(in, 1);
                        SET(in->dst, 1);
                        changed = 1;
                        break;
                    }
                    if (in->op == IR_SUB && a == 0) {

                        in->op = IR_NEG;
                        in->a = in->b;
                        in->b = -1;
                        if (kb) SET(in->dst, -kval[in->a]); else KILL(in->dst);
                        changed = 1;
                        break;
                    }
                }

                KILL(in->dst);
                break;
            }

            case IR_JZ:
            case IR_JNZ:
                if (IS_KNOWN(in->a)) {
                    int64_t v = kval[in->a];
                    int take = (in->op == IR_JZ) ? (v == 0) : (v != 0);
                    if (take) {
                        in->op = IR_JMP;
                        in->a = -1;
                    } else {
                        in->op = IR_NOP;
                        in->a = -1;
                        in->imm = 0;
                    }
                    changed = 1;
                }
                break;

            case IR_JMP:

                if (i + 1 < f->inst_count) {
                    IrInst *n = &f->insts[i + 1];
                    if (n->op == IR_LABEL && n->imm == in->imm) {
                        in->op = IR_NOP;
                        changed = 1;
                        break;
                    }
                }

                for (int j = 0; j < f->inst_count; j++) {
                    IrInst *lab = &f->insts[j];
                    if (lab->op != IR_LABEL || lab->imm != in->imm) continue;
                    int k = j + 1;
                    while (k < f->inst_count && f->insts[k].op == IR_NOP) k++;
                    if (k < f->inst_count && f->insts[k].op == IR_JMP &&
                        f->insts[k].imm != in->imm) {
                        in->imm = f->insts[k].imm;
                        changed = 1;
                    }
                    break;
                }
                break;

            case IR_LOAD:
            case IR_LEA_STR:
            case IR_LEA_LOCAL:
            case IR_ARG:
            case IR_RET:
            case IR_COMMENT:
                if (in->name && (in->name[0] == '!' || strcmp(in->name, "__store_sret") == 0))
                    KILL_ALL();
                else if (in->dst >= 0)
                    KILL(in->dst);
                break;

            case IR_NOP:
            default:
                if (in->dst >= 0)
                    KILL(in->dst);
                break;
        }
    }

#undef KILL_ALL
#undef KILL
#undef SET
#undef IS_KNOWN

    free(kval);
    free(known);


    {
        int reachable = 1;
        for (int i = 0; i < f->inst_count; i++) {
            IrInst *in = &f->insts[i];
            if (in->op == IR_LABEL) {
                reachable = 1;
                continue;
            }
            if (!reachable) {
                if (in->op != IR_NOP) {
                    free(in->name);
                    in->name = NULL;
                    in->op = IR_NOP;
                    changed = 1;
                }
                continue;
            }
            if (in->op == IR_JMP || in->op == IR_RET)
                reachable = 0;
        }
    }


    int w = 0;
    for (int r = 0; r < f->inst_count; r++) {
        if (f->insts[r].op == IR_NOP) {
            free(f->insts[r].name);
            f->insts[r].name = NULL;
            continue;
        }
        if (w != r)
            f->insts[w] = f->insts[r];
        w++;
    }
    if (w != f->inst_count) changed = 1;
    f->inst_count = w;

    return changed;
}

static void ir_opt_func(IrFunc *f) {
    if (!f || f->inst_count <= 0) return;
    for (int pass = 0; pass < 8; pass++) {
        if (!ir_opt_pass(f)) break;
    }
}

void ir_optimize_module(IrModule *mod) {
    if (!mod) return;
    for (int i = 0; i < mod->func_count; i++)
        ir_opt_func(&mod->funcs[i]);
}

