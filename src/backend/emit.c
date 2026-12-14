//emit.c

//
// Role: default backend - IR to NASM assembly text.
// Embeds the large in-asm runtime (print, bounds, generators, async).
// This path is the behavioural reference for the experimental -native backend.
//
#include "../compiler.h"
#include "../ir.h"
#include "../rmox_float.h"
#include "priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <limits.h>
#include <ctype.h>

static void emitf(FILE *out, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(out, fmt, ap);
    va_end(ap);
    fputc('\n', out);
}


static int slot_off(int vreg) {
    return -8 * (vreg + 1);
}


#define RA_NCALLER 4
#define RA_NCALLEE 5
#define RA_NREGS   (RA_NCALLER + RA_NCALLEE)

static const char *ra_names[RA_NREGS] = {
     "r10", "r11", "r8", "r9",
     "rbx", "r12", "r13", "r14", "r15"
};
static int ra_is_callee(int r) { return r >= RA_NCALLER; }

static int ir_uses_v(IrInst *in, int v) {
    if (v < 0) return 0;
    if (in->a == v) return 1;
    if (in->b == v && (in->op == IR_ADD || in->op == IR_SUB || in->op == IR_MUL ||
        in->op == IR_DIV || in->op == IR_MOD || in->op == IR_SHL || in->op == IR_SHR ||
        in->op == IR_CMPEQ || in->op == IR_CMPNE ||
        in->op == IR_CMPLT || in->op == IR_CMPLE || in->op == IR_CMPGT || in->op == IR_CMPGE ||
        in->op == IR_AND || in->op == IR_OR || in->op == IR_BAND || in->op == IR_BOR || in->op == IR_BXOR || in->op == IR_STORE ||
        in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV ||
        in->op == IR_FCMPEQ || in->op == IR_FCMPNE || in->op == IR_FCMPLT ||
        in->op == IR_FCMPLE || in->op == IR_FCMPGT || in->op == IR_FCMPGE))
        return 1;
    return 0;
}

static int ir_defs_v(IrInst *in, int v) {
    if (v < 0 || in->dst != v) return 0;
    switch (in->op) {
        case IR_IMM: case IR_COPY: case IR_ADD: case IR_SUB: case IR_MUL:
        case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR: case IR_NEG: case IR_NOT:
        case IR_CMPEQ: case IR_CMPNE: case IR_CMPLT: case IR_CMPLE:
        case IR_CMPGT: case IR_CMPGE: case IR_AND: case IR_OR:
        case IR_BAND: case IR_BOR: case IR_BXOR:
        case IR_LEA_STR: case IR_LEA_LOCAL: case IR_LEA_FUNC: case IR_LOAD: case IR_CALL:
        case IR_CALL_INDIRECT:
        case IR_FIMM: case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
        case IR_FNEG: case IR_FCMPEQ: case IR_FCMPNE: case IR_FCMPLT:
        case IR_FCMPLE: case IR_FCMPGT: case IR_FCMPGE: case IR_I2F: case IR_F2I:
            return 1;
        default: return 0;
    }
}


static void ra_allocate(IrFunc *f, int *alloc, int *used_callee_mask, int *out_start, int *out_end) {
    int nv = f->n_vregs;
    *used_callee_mask = 0;
    for (int v = 0; v < nv; v++) alloc[v] = -1;
    if (nv <= 0) return;

    int *start = xmalloc(sizeof(int) * (size_t)nv);
    int *end = xmalloc(sizeof(int) * (size_t)nv);
    int *cross = xmalloc(sizeof(int) * (size_t)nv);
    for (int v = 0; v < nv; v++) {
        start[v] = -1;
        end[v] = -1;
        cross[v] = 0;
    }

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];
        for (int v = 0; v < nv; v++) {
            if (ir_defs_v(in, v) || ir_uses_v(in, v) ||
                (in->op == IR_ARG && in->a == v) ||
                (in->op == IR_RET && in->a == v) ||
                ((in->op == IR_JZ || in->op == IR_JNZ) && in->a == v)) {
                if (start[v] < 0) start[v] = i;
                end[v] = i;
            }
        }
    }
    for (int i = 0; i < f->inst_count; i++) {
        if (f->insts[i].op != IR_CALL) continue;
        for (int v = 0; v < nv; v++) {
            if (start[v] >= 0 && start[v] < i && end[v] > i)
                cross[v] = 1;
        }
    }

    for (int v = 0; v < f->n_params && v < nv; v++) {
        cross[v] = 1;
        start[v] = -1;
    }

    int *order = xmalloc(sizeof(int) * (size_t)nv);
    int nord = 0;
    for (int v = 0; v < nv; v++)
        if (start[v] >= 0) order[nord++] = v;

    for (int i = 0; i < nord; i++)
        for (int j = i + 1; j < nord; j++) {
            int si = start[order[i]], sj = start[order[j]];
            int li = end[order[i]] - start[order[i]];
            int lj = end[order[j]] - start[order[j]];
            if (sj < si || (sj == si && lj > li)) {
                int t = order[i]; order[i] = order[j]; order[j] = t;
            }
        }

    int active_r[RA_NREGS];
    int active_v[RA_NREGS];
    int nact = 0;

    for (int oi = 0; oi < nord; oi++) {
        int v = order[oi];

        for (int a = 0; a < nact; ) {
            if (end[active_v[a]] < start[v]) {
                active_r[a] = active_r[nact - 1];
                active_v[a] = active_v[nact - 1];
                nact--;
            } else a++;
        }


        int rlo = cross[v] ? RA_NCALLER : 0;
        int rhi = cross[v] ? RA_NREGS : RA_NCALLER;

        int chosen = -1;
        for (int pass = 0; pass < 2 && chosen < 0; pass++) {
            int lo = (pass == 0) ? rlo : 0;
            int hi = (pass == 0) ? rhi : RA_NREGS;
            if (pass == 1 && cross[v]) {

                lo = RA_NCALLER;
                hi = RA_NREGS;
            }
            for (int r = lo; r < hi; r++) {
                int busy = 0;
                for (int a = 0; a < nact; a++)
                    if (active_r[a] == r) { busy = 1; break; }
                if (!busy) { chosen = r; break; }
            }
        }

        if (chosen >= 0) {
            alloc[v] = chosen;
            if (ra_is_callee(chosen))
                *used_callee_mask |= (1 << (chosen - RA_NCALLER));
            active_r[nact] = chosen;
            active_v[nact] = v;
            nact++;
        }

    }

    if (out_start && out_end) {
        for (int v = 0; v < nv; v++) {
            out_start[v] = start[v];
            out_end[v] = end[v];
        }
    }
    free(start); free(end); free(cross); free(order);
}


static void ra_load(FILE *out, int *ra, int v, const char *dst) {
    if (v < 0) {
        emitf(out, "    xor %s, %s", dst, dst);
        return;
    }
    (void)ra;
    emitf(out, "    mov %s, [rbp%d]", dst, slot_off(v));
}

static void ra_store(FILE *out, int *ra, int v, const char *src) {
    if (v < 0) return;

    emitf(out, "    mov [rbp%d], %s", slot_off(v), src);
    if (ra && ra[v] >= 0)
        emitf(out, "    mov %s, %s", ra_names[ra[v]], src);
}

//emit 64-bit immediate: use movabs when not sign-extendable 32-bit

static int imm32s(int64_t v) {
    return v >= (int64_t)INT32_MIN && v <= (int64_t)INT32_MAX;
}
static void emit_mov_imm(FILE *out, const char *reg, int64_t v) {
    if (imm32s(v))
        emitf(out, "    mov %s, %lld", reg, (long long)v);
    else
        emitf(out, "    mov %s, %lld", reg, (long long)v); //NASM accepts 64-bit mov r64, imm64

}
static void emit_binop_imm(FILE *out, const char *op, int64_t v) {
    //add/sub/and/or/xor/cmp/imul with r64, imm only allow sign-extended 32-bit

    if (imm32s(v))
        emitf(out, "    %s rax, %lld", op, (long long)v);
    else {
        emit_mov_imm(out, "rbx", v);
        emitf(out, "    %s rax, rbx", op);
    }
}

static void emit_func(FILE *out, IrFunc *f) {
    emitf(out, "");
    if (f->is_async)
        emitf(out, "; async function");
    if (f->is_gen)
        emitf(out, "; generator function");
    emitf(out, "global %s", f->name);
    emitf(out, "%s:", f->name);
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");

    int frame = f->n_vregs * 8 + 16;
    if (frame < 32) frame = 32;
    frame = (frame + 15) & ~15;
    emitf(out, "    sub rsp, %d", frame);
    emitf(out, "    ; frame %d bytes for %d vregs", frame, f->n_vregs);

    int *ra = NULL;
    int *ra_start = NULL;
    int *ra_end = NULL;
    int used_callee = 0;
    if (f->n_vregs > 0) {
        ra = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_start = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_end = xmalloc(sizeof(int) * (size_t)f->n_vregs);
        ra_allocate(f, ra, &used_callee, ra_start, ra_end);

        int nreg = 0;
        for (int v = 0; v < f->n_vregs; v++) if (ra[v] >= 0) nreg++;
        if (nreg > 0)
            emitf(out, "    ; regalloc: %d/%d vregs in regs (callee_mask=0x%x)",
                  nreg, f->n_vregs, used_callee);

        int ncal = 0;
        for (int ci = 0; ci < RA_NCALLEE; ci++) {
            if (used_callee & (1 << ci)) {
                emitf(out, "    push %s", ra_names[RA_NCALLER + ci]);
                ncal++;
            }
        }
        //keep 16-byte stack alignment after odd number of callee pushes

        if (ncal & 1)
            emitf(out, "    sub rsp, 8");
    }


    static const char *arg_regs[] = {"rdi", "rsi", "rdx", "rcx", "r8", "r9"};
    for (int i = 0; i < f->n_params && i < 6; i++) {
        emitf(out, "    mov [rbp%d], %s", slot_off(i), arg_regs[i]);
    }
        //stack args: arg7 at [rbp+16], arg8 at [rbp+24], ...
    for (int i = 6; i < f->n_params; i++) {
        emitf(out, "    mov rax, [rbp+%d]", 16 + (i - 6) * 8);
        emitf(out, "    mov [rbp%d], rax", slot_off(i));
    }


    if (f->is_gen) {
        emitf(out, "    ; --- generator resume ---");
        emitf(out, "    mov rax, [rel gen_%s_state]", f->name);
        emitf(out, "    test rax, rax");
        emitf(out, "    jz .L%s_body", f->name);

        for (int v = 0; v < f->n_vregs; v++) {
            emitf(out, "    mov rbx, [rel gen_%s_save + %d]", f->name, v * 8);
            emitf(out, "    mov [rbp%d], rbx", slot_off(v));
        }
        for (int yi = 0; yi < f->yield_count; yi++) {
            emitf(out, "    cmp rax, %d", yi + 1);
            emitf(out, "    je .L%d", f->yield_labels[yi]);
        }

        emitf(out, "    xor rax, rax");
        emitf(out, "    mov rsp, rbp");
        emitf(out, "    pop rbp");
        emitf(out, "    ret");
        emitf(out, ".L%s_body:", f->name);
    }


    int arg_buf[64];
    int arg_n = 0;
    int dead = 0;
    int rax_v = -1;

    int64_t *imm_of = NULL;
    unsigned char *imm_known = NULL;
    if (f->n_vregs > 0) {
        imm_of = xmalloc(sizeof(int64_t) * (size_t)f->n_vregs);
        imm_known = xmalloc((size_t)f->n_vregs);
        memset(imm_known, 0, (size_t)f->n_vregs);
    }
#define KILL_IMM(v) do { if ((v) >= 0 && (v) < f->n_vregs) imm_known[(v)] = 0; } while (0)
#define SET_IMM(v, val) do { if ((v) >= 0 && (v) < f->n_vregs) { imm_of[(v)] = (val); imm_known[(v)] = 1; } } while (0)

    for (int i = 0; i < f->inst_count; i++) {
        IrInst *in = &f->insts[i];
        if (dead && in->op != IR_LABEL && in->op != IR_COMMENT)
            continue;
        if (in->op == IR_LABEL) {
            dead = 0;
            rax_v = -1;
            if (imm_known) memset(imm_known, 0, (size_t)f->n_vregs);
        }
        switch (in->op) {
            case IR_NOP:
                break;
            case IR_LABEL:
                emitf(out, ".L%d:", (int)in->imm);
                break;
            case IR_COMMENT:
                if (in->name && strcmp(in->name, "__capture_rdx") == 0 && in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rdx", slot_off(in->dst));
                    if (ra && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rdx", ra_names[ra[in->dst]]);
                    KILL_IMM(in->dst);
                    rax_v = -1;
                } else if (in->name && strcmp(in->name, "__load_sret") == 0 && in->dst >= 0) {
                                        //imm = field index >= 2
                    emitf(out, "    mov rax, [rel __rmox_sret + %d]", (int)in->imm * 8);
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                    KILL_IMM(in->dst);
                    rax_v = in->dst;
                } else if (in->name && strcmp(in->name, "__store_sret") == 0 && in->a >= 0) {
                    emitf(out, "    mov rax, [rbp%d]", slot_off(in->a));
                    emitf(out, "    mov [rel __rmox_sret + %d], rax", (int)in->imm * 8);
                } else if (in->name && in->name[0] == '!') {
                    emitf(out, "    %s", in->name + 1); //raw inline asm
                } else if (in->name) {
                    emitf(out, "    ; %s", in->name);
                }
                break;
            case IR_IMM:
                if (in->imm == 0)
                    emitf(out, "    xor rax, rax");
                else
                    emit_mov_imm(out, "rax", in->imm);
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                SET_IMM(in->dst, in->imm);
                break;
            case IR_COPY:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                if (imm_known && in->a >= 0 && in->a < f->n_vregs && imm_known[in->a])
                    SET_IMM(in->dst, imm_of[in->a]);
                else
                    KILL_IMM(in->dst);
                break;
            case IR_ADD: case IR_SUB: case IR_MUL: case IR_DIV: case IR_MOD: case IR_SHL: case IR_SHR:
            case IR_CMPEQ: case IR_CMPNE: case IR_CMPLT: case IR_CMPLE:
            case IR_CMPGT: case IR_CMPGE: case IR_AND: case IR_OR: case IR_BAND: case IR_BOR: case IR_BXOR: {
                int b_imm = (imm_known && in->b >= 0 && in->b < f->n_vregs && imm_known[in->b]);
                int64_t bval = b_imm ? imm_of[in->b] : 0;
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                if (!b_imm)
                    ra_load(out, ra, in->b, "rbx");
                switch (in->op) {
                    case IR_ADD:
                        if (b_imm) emit_binop_imm(out, "add", bval);
                        else emitf(out, "    add rax, rbx");
                        break;
                    case IR_SUB:
                        if (b_imm) emit_binop_imm(out, "sub", bval);
                        else emitf(out, "    sub rax, rbx");
                        break;
                    case IR_MUL:
                        if (b_imm) emit_binop_imm(out, "imul", bval);
                        else emitf(out, "    imul rax, rbx");
                        break;
                    case IR_DIV:
                        if (b_imm) {
                            if (bval == 0) emitf(out, "    jmp __rmox_div0");
                            else {
                                emit_mov_imm(out, "rbx", bval);
                                emitf(out, "    cqo");
                                emitf(out, "    idiv rbx");
                            }
                        } else {
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    jz __rmox_div0");
                            emitf(out, "    cqo");
                            emitf(out, "    idiv rbx");
                        }
                        break;
                    case IR_MOD:
                        if (b_imm) {
                            if (bval == 0) emitf(out, "    jmp __rmox_div0");
                            else {
                                emit_mov_imm(out, "rbx", bval);
                                emitf(out, "    cqo");
                                emitf(out, "    idiv rbx");
                                emitf(out, "    mov rax, rdx");
                            }
                        } else {
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    jz __rmox_div0");
                            emitf(out, "    cqo");
                            emitf(out, "    idiv rbx");
                            emitf(out, "    mov rax, rdx");
                        }
                        break;
                    case IR_SHL:
                        if (b_imm) {
                            emitf(out, "    mov rcx, %lld", (long long)(bval & 63));
                            emitf(out, "    shl rax, cl");
                        } else {
                            emitf(out, "    mov rcx, rbx");
                            emitf(out, "    shl rax, cl");
                        }
                        break;
                    case IR_SHR:
                        if (b_imm) {
                            emitf(out, "    mov rcx, %lld", (long long)(bval & 63));
                            emitf(out, "    sar rax, cl");
                        } else {
                            emitf(out, "    mov rcx, rbx");
                            emitf(out, "    sar rax, cl");
                        }
                        break;
                    case IR_CMPEQ:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    sete al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPNE:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setne al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPLT:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setl al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPLE:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setle al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPGT:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setg al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_CMPGE:
                        if (b_imm) emit_binop_imm(out, "cmp", bval);
                        else emitf(out, "    cmp rax, rbx");
                        emitf(out, "    setge al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_AND:
                        if (!b_imm) {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    setne bl");
                            emitf(out, "    movzx rbx, bl");
                            emitf(out, "    and rax, rbx");
                        } else {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            if (!bval)
                                emitf(out, "    xor rax, rax");
                        }
                        break;
                    case IR_OR:
                        if (!b_imm) {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                            emitf(out, "    test rbx, rbx");
                            emitf(out, "    setne bl");
                            emitf(out, "    movzx rbx, bl");
                            emitf(out, "    or rax, rbx");
                        } else if (bval) {
                            emitf(out, "    mov rax, 1");
                        } else {
                            emitf(out, "    test rax, rax");
                            emitf(out, "    setne al");
                            emitf(out, "    movzx rax, al");
                        }
                        break;
                    case IR_BAND:
                        if (b_imm) emit_binop_imm(out, "and", bval);
                        else emitf(out, "    and rax, rbx");
                        break;
                    case IR_BOR:
                        if (b_imm) emit_binop_imm(out, "or", bval);
                        else emitf(out, "    or rax, rbx");
                        break;
                    case IR_BXOR:
                        if (b_imm) emit_binop_imm(out, "xor", bval);
                        else emitf(out, "    xor rax, rbx");
                        break;
                    default: break;
                }
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                KILL_IMM(in->dst);
                break;
            }
            case IR_NEG:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    neg rax");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_BNOT:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    not rax");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_NOT:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    sete al");
                emitf(out, "    movzx rax, al");
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_LEA_STR:
                emitf(out, "    lea rax, [rel str_%d]", (int)in->imm);
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_JMP:
                emitf(out, "    jmp .L%d", (int)in->imm);
                rax_v = -1;
                break;
            case IR_JZ:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    jz .L%d", (int)in->imm);
                break;
            case IR_JNZ:
                if (rax_v != in->a)
                    ra_load(out, ra, in->a, "rax");
                emitf(out, "    test rax, rax");
                emitf(out, "    jnz .L%d", (int)in->imm);
                break;
            case IR_ARG:
                if (arg_n < 64)
                    arg_buf[arg_n++] = in->a;
                break;
            case IR_CALL:
                if (in->name && strcmp(in->name, "__rmox_exit") == 0) {
                    emitf(out, "    mov rdi, 1");
                    emitf(out, "    mov rax, 60");
                    emitf(out, "    syscall");
                    rax_v = -1;
                } else {
                    static const char *regs[] = {"rdi","rsi","rdx","rcx","r8","r9"};
                    if (arg_n == 0)
                        emitf(out, "    xor rdi, rdi");
                    for (int a = 0; a < arg_n && a < 6; a++) {
                        if (a == 0 && rax_v == arg_buf[a])
                            emitf(out, "    mov rdi, rax");
                        else
                            ra_load(out, ra, arg_buf[a], regs[a]);
                    }
                                        //System V: args 7+ on stack, right-to-left, 16-byte aligned
                    if (arg_n > 6) {
                        int extra = arg_n - 6;
                        int bytes = extra * 8;
                        if (bytes % 16) bytes += 8;
                        emitf(out, "    sub rsp, %d", bytes);
                        for (int a = 6; a < arg_n; a++) {
                            ra_load(out, ra, arg_buf[a], "rax");
                            emitf(out, "    mov [rsp+%d], rax", (a - 6) * 8);
                        }
                    }

                    if (ra && ra_start && ra_end) {
                        for (int v = 0; v < f->n_vregs; v++) {
                            int r = ra[v];
                            if (r >= 0 && r < RA_NCALLER &&
                                ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                                emitf(out, "    mov [rbp%d], %s", slot_off(v), ra_names[r]);
                        }
                    }
                    emitf(out, "    call %s", in->name ? in->name : "unknown");
                    if (arg_n > 6) {
                        int extra = arg_n - 6;
                        int bytes = extra * 8;
                        if (bytes % 16) bytes += 8;
                        emitf(out, "    add rsp, %d", bytes);
                    }
                    if (ra && ra_start && ra_end) {
                        for (int v = 0; v < f->n_vregs; v++) {
                            int r = ra[v];
                            if (r >= 0 && r < RA_NCALLER && v != in->dst &&
                                ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                                emitf(out, "    mov %s, [rbp%d]", ra_names[r], slot_off(v));
                        }
                    }
                    if (in->dst >= 0) {
                        emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                        if (ra && ra[in->dst] >= 0)
                            emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                        rax_v = in->dst;
                        KILL_IMM(in->dst);
                    } else {
                        rax_v = -1;
                    }
                }
                arg_n = 0;
                break;
            case IR_LEA_LOCAL:
                emitf(out, "    lea rax, [rbp%d]", slot_off(in->a));
                ra_store(out, ra, in->dst, "rax");
                rax_v = in->dst;
                break;
            case IR_LOAD: {
                int dst = in->dst;
                if (in->b > 0) {
                    int base = (int)in->imm;
                    int idxv = in->a;
                    int alen = in->b;
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    emitf(out, "    cmp rax, %d", alen);
                    emitf(out, "    jae __rmox_bounds");
                    emitf(out, "    cmp rax, 0");
                    emitf(out, "    jl __rmox_bounds");
                    emitf(out, "    imul rax, 8");
                    emitf(out, "    lea rbx, [rbp%d]", slot_off(base));
                    emitf(out, "    add rbx, rax");
                    emitf(out, "    mov rax, [rbx]");
                    ra_store(out, ra, dst, "rax");
                } else {
                    if (rax_v != in->a)
                        emitf(out, "    mov rax, [rbp%d]", slot_off(in->a));
                    if (in->imm != 0)
                        emitf(out, "    add rax, %lld", (long long)in->imm);
                    if (in->name && strcmp(in->name, "byte") == 0)
                        emitf(out, "    movzx rax, byte [rax]");
                    else
                        emitf(out, "    mov rax, [rax]");
                    ra_store(out, ra, dst, "rax");
                }
                rax_v = dst;
                break;
            }
            case IR_STORE: {
                int idxv = in->a;
                int val = in->b;
                if (in->name && strcmp(in->name, "ptr") == 0) {
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    emitf(out, "    mov rbx, [rbp%d]", slot_off(val));
                    emitf(out, "    mov [rax], rbx");
                } else {
                    int base = (int)in->imm;
                    int alen = in->name ? atoi(in->name) : 0;
                    emitf(out, "    mov rax, [rbp%d]", slot_off(idxv));
                    if (alen > 0) {
                        emitf(out, "    cmp rax, %d", alen);
                        emitf(out, "    jae __rmox_bounds");
                        emitf(out, "    cmp rax, 0");
                        emitf(out, "    jl __rmox_bounds");
                    }
                    emitf(out, "    imul rax, 8");
                    emitf(out, "    lea rbx, [rbp%d]", slot_off(base));
                    emitf(out, "    add rbx, rax");
                    emitf(out, "    mov rax, [rbp%d]", slot_off(val));
                    emitf(out, "    mov [rbx], rax");
                }
                rax_v = -1;
                break;
            }
            case IR_RET:
                if (f->is_gen)
                    emitf(out, "    mov qword [rel gen_%s_state], 0", f->name);
                if (in->imm >= 2 && in->a >= 0) {
                    ra_load(out, ra, in->a, "rax");
                    if (in->b >= 0)
                        ra_load(out, ra, in->b, "rdx");
                    else
                        emitf(out, "    xor rdx, rdx");
                } else if (in->a >= 0) {
                    if (rax_v != in->a)
                        ra_load(out, ra, in->a, "rax");
                } else {
                    emitf(out, "    xor rax, rax");
                }
                {
                    int ncal = 0;
                    for (int ci = 0; ci < RA_NCALLEE; ci++)
                        if (used_callee & (1 << ci)) ncal++;
                    if (ncal & 1)
                        emitf(out, "    add rsp, 8");
                }
                for (int ci = RA_NCALLEE - 1; ci >= 0; ci--) {
                    if (used_callee & (1 << ci))
                        emitf(out, "    pop %s", ra_names[RA_NCALLER + ci]);
                }
                emitf(out, "    mov rsp, rbp");
                emitf(out, "    pop rbp");
                emitf(out, "    ret");
                dead = 1;
                rax_v = -1;
                break;
            case IR_YIELD: {
                int resume = (int)in->imm;
                int yidx = 0;
                for (int yi = 0; yi < f->yield_count; yi++) {
                    if (f->yield_labels[yi] == resume) { yidx = yi + 1; break; }
                }
                emitf(out, "    ; --- yield -> resume .L%d (state=%d) ---", resume, yidx);
                for (int v = 0; v < f->n_vregs; v++) {
                    emitf(out, "    mov rax, [rbp%d]", slot_off(v));
                    emitf(out, "    mov [rel gen_%s_save + %d], rax", f->name, v * 8);
                }
                emitf(out, "    mov qword [rel gen_%s_state], %d", f->name, yidx);
                if (in->a >= 0)
                    emitf(out, "    mov rax, [rbp%d]", slot_off(in->a));
                else
                    emitf(out, "    xor rax, rax");
                {
                    int ncal = 0;
                    for (int ci = 0; ci < RA_NCALLEE; ci++)
                        if (used_callee & (1 << ci)) ncal++;
                    if (ncal & 1)
                        emitf(out, "    add rsp, 8");
                }
                for (int ci = RA_NCALLEE - 1; ci >= 0; ci--) {
                    if (used_callee & (1 << ci))
                        emitf(out, "    pop %s", ra_names[RA_NCALLER + ci]);
                }
                emitf(out, "    mov rsp, rbp");
                emitf(out, "    pop rbp");
                emitf(out, "    ret");
                dead = 1;
                rax_v = -1;
                break;
            }
            case IR_FIMM: {
                uint32_t bits = (uint32_t)(uint64_t)in->imm;
                emitf(out, "    mov eax, 0x%08x", (unsigned)bits);
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV:
            case IR_FCMPEQ: case IR_FCMPNE: case IR_FCMPLT: case IR_FCMPLE:
            case IR_FCMPGT: case IR_FCMPGE: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                if (in->b >= 0) {
                    ra_load(out, ra, in->b, "rbx");
                    emitf(out, "    movd xmm1, ebx");
                } else {
                    emitf(out, "    pxor xmm1, xmm1");
                }
                switch (in->op) {
                    case IR_FADD: emitf(out, "    addss xmm0, xmm1"); break;
                    case IR_FSUB: emitf(out, "    subss xmm0, xmm1"); break;
                    case IR_FMUL: emitf(out, "    mulss xmm0, xmm1"); break;
                    case IR_FDIV:
                        emitf(out, "    divss xmm0, xmm1");
                        break;
                    case IR_FCMPEQ:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    sete al");
                        emitf(out, "    setnp ah");
                        emitf(out, "    and al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPNE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setne al");
                        emitf(out, "    setp ah");
                        emitf(out, "    or al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPLT:
                        //true only if ordered and below (not NaN)

                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setb al");
                        emitf(out, "    setnp ah");
                        emitf(out, "    and al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPLE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setbe al");
                        emitf(out, "    setnp ah");
                        emitf(out, "    and al, ah");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPGT:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    seta al");
                        emitf(out, "    movzx rax, al");
                        break;
                    case IR_FCMPGE:
                        emitf(out, "    ucomiss xmm0, xmm1");
                        emitf(out, "    setae al");
                        emitf(out, "    movzx rax, al");
                        break;
                    default: break;
                }
                if (in->op == IR_FADD || in->op == IR_FSUB || in->op == IR_FMUL || in->op == IR_FDIV) {
                    emitf(out, "    movd eax, xmm0");
                    emitf(out, "    mov eax, eax");
                }
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_FNEG: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                emitf(out, "    mov eax, 0x80000000");
                emitf(out, "    movd xmm1, eax");
                emitf(out, "    xorps xmm0, xmm1");
                emitf(out, "    movd eax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_I2F: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    cvtsi2ss xmm0, rax");
                emitf(out, "    movd eax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_F2I: {
                if (in->a >= 0) ra_load(out, ra, in->a, "rax");
                else emitf(out, "    xor rax, rax");
                emitf(out, "    movd xmm0, eax");
                emitf(out, "    cvttss2si rax, xmm0");
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_LEA_FUNC: {
                const char *fn = in->name ? in->name : "unknown";
                emitf(out, "    lea rax, [rel %s]", fn);
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                break;
            }
            case IR_CALL_INDIRECT: {
                static const char *regs[] = {"rdi","rsi","rdx","rcx","r8","r9"};
                if (arg_n == 0)
                    emitf(out, "    xor rdi, rdi");
                for (int a = 0; a < arg_n && a < 6; a++) {
                    if (a == 0 && rax_v == arg_buf[a])
                        emitf(out, "    mov rdi, rax");
                    else
                        ra_load(out, ra, arg_buf[a], regs[a]);
                }
                if (arg_n > 6) {
                    int extra = arg_n - 6;
                    int bytes = extra * 8;
                    if (bytes % 16) bytes += 8;
                    emitf(out, "    sub rsp, %d", bytes);
                    for (int a = 6; a < arg_n; a++) {
                        ra_load(out, ra, arg_buf[a], "rax");
                        emitf(out, "    mov [rsp+%d], rax", (a - 6) * 8);
                    }
                }
                if (in->a >= 0) {
                    if (rax_v != in->a)
                        ra_load(out, ra, in->a, "rax");
                } else {
                    emitf(out, "    xor rax, rax");
                }
                if (ra && ra_start && ra_end) {
                    for (int v = 0; v < f->n_vregs; v++) {
                        int r = ra[v];
                        if (r >= 0 && r < RA_NCALLER &&
                            ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                            emitf(out, "    mov [rbp%d], %s", slot_off(v), ra_names[r]);
                    }
                }
                emitf(out, "    call rax");
                if (arg_n > 6) {
                    int extra = arg_n - 6;
                    int bytes = extra * 8;
                    if (bytes % 16) bytes += 8;
                    emitf(out, "    add rsp, %d", bytes);
                }
                if (ra && ra_start && ra_end) {
                    for (int v = 0; v < f->n_vregs; v++) {
                        int r = ra[v];
                        if (r >= 0 && r < RA_NCALLER && v != in->dst &&
                            ra_start[v] >= 0 && ra_start[v] < i && ra_end[v] > i)
                            emitf(out, "    mov %s, [rbp%d]", ra_names[r], slot_off(v));
                    }
                }
                if (in->dst >= 0) {
                    emitf(out, "    mov [rbp%d], rax", slot_off(in->dst));
                    if (ra && in->dst < f->n_vregs && ra[in->dst] >= 0)
                        emitf(out, "    mov %s, rax", ra_names[ra[in->dst]]);
                }
                rax_v = in->dst;
                arg_n = 0;
                break;
            }
            default:
                emitf(out, "    ; unhandled ir %d", (int)in->op);
                fprintf(stderr, "rmoxc: internal: unhandled IR op %d in emit\n", (int)in->op);
                break;
        }
    }
    free(imm_of);
    free(imm_known);
    free(ra);
    free(ra_start);
    free(ra_end);
#undef SET_IMM
}

bool ir_emit(Compiler *c, IrModule *mod, const char *out_path) {
    FILE *out = fopen(out_path, "w");
    if (!out) {
        fprintf(stderr, "cannot open %s\n", out_path);
        return false;
    }
    c->out = out;

    emitf(out, "; rMox IR-generated code");
    emitf(out, "bits 64");
    emitf(out, "default rel");
    emitf(out, "section .text");


    emitf(out, "__rmox_bounds:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    lea rsi, [rel __rmox_bounds_msg]");
    emitf(out, "    mov rdx, 25");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, 60");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    syscall");


    emitf(out, "__rmox_div0:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    lea rsi, [rel __rmox_div0_msg]");
    emitf(out, "    mov rdx, 16");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, 60");
    emitf(out, "    mov rdi, 3");
    emitf(out, "    syscall");


    //
    // 2.2 stdlib helpers
    //
    emitf(out, "min:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rax, rdi");
    emitf(out, "    cmp rax, rsi");
    emitf(out, "    jle .min_done");
    emitf(out, "    mov rax, rsi");
    emitf(out, ".min_done:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "max:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rax, rdi");
    emitf(out, "    cmp rax, rsi");
    emitf(out, "    jge .max_done");
    emitf(out, "    mov rax, rsi");
    emitf(out, ".max_done:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "assert:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jnz .assert_ok");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 2");
    emitf(out, "    lea rsi, [rel __rmox_assert_msg]");
    emitf(out, "    mov rdx, 15");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, 60");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    syscall");
    emitf(out, ".assert_ok:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "strlen:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rsi, rdi");
    emitf(out, "    xor rax, rax");
    emitf(out, ".strlen_loop:");
    emitf(out, "    cmp byte [rsi + rax], 0");
    emitf(out, "    je .strlen_done");
    emitf(out, "    inc rax");
    emitf(out, "    jmp .strlen_loop");
    emitf(out, ".strlen_done:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcmp:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, ".strcmp_loop:");
    emitf(out, "    mov al, [rdi]");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    cmp al, bl");
    emitf(out, "    jne .strcmp_diff");
    emitf(out, "    test al, al");
    emitf(out, "    jz .strcmp_eq");
    emitf(out, "    inc rdi");
    emitf(out, "    inc rsi");
    emitf(out, "    jmp .strcmp_loop");
    emitf(out, ".strcmp_eq:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    jmp .strcmp_end");
    emitf(out, ".strcmp_diff:");
    emitf(out, "    movzx eax, al");
    emitf(out, "    movzx ebx, bl");
    emitf(out, "    sub rax, rbx");
    emitf(out, ".strcmp_end:");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcpy:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    mov rax, rdi");
    emitf(out, ".strcpy_loop:");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    mov [rdi], bl");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test bl, bl");
    emitf(out, "    jnz .strcpy_loop");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "strcat:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    mov rax, rdi");
    emitf(out, ".strcat_find:");
    emitf(out, "    cmp byte [rdi], 0");
    emitf(out, "    je .strcat_copy");
    emitf(out, "    inc rdi");
    emitf(out, "    jmp .strcat_find");
    emitf(out, ".strcat_copy:");
    emitf(out, "    mov bl, [rsi]");
    emitf(out, "    mov [rdi], bl");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test bl, bl");
    emitf(out, "    jnz .strcat_copy");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    // managed strings: str_concat(a,b) -> new buffer a+b, rotating 16x1KB pool
    emitf(out, "str_concat:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    push r12");
    emitf(out, "    push r13");
    emitf(out, "    mov r12, rdi");
    emitf(out, "    mov r13, rsi");
    emitf(out, "    mov rax, [rel __rmox_cat_i]");
    emitf(out, "    mov rcx, rax");
    emitf(out, "    inc rax");
    emitf(out, "    and rax, 15");
    emitf(out, "    mov [rel __rmox_cat_i], rax");
    emitf(out, "    imul rcx, 1024");
    emitf(out, "    lea rbx, [rel __rmox_catbufs]");
    emitf(out, "    add rbx, rcx");
    emitf(out, "    mov rdi, rbx");
    emitf(out, "    mov rsi, r12");
    emitf(out, "    test rsi, rsi");
    emitf(out, "    jz .sc_aempty");
    emitf(out, ".sc_copya:");
    emitf(out, "    mov al, [rsi]");
    emitf(out, "    mov [rdi], al");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test al, al");
    emitf(out, "    jnz .sc_copya");
    emitf(out, "    dec rdi");
    emitf(out, "    jmp .sc_b");
    emitf(out, ".sc_aempty:");
    emitf(out, "    mov byte [rdi], 0");
    emitf(out, ".sc_b:");
    emitf(out, "    mov rsi, r13");
    emitf(out, "    test rsi, rsi");
    emitf(out, "    jz .sc_done");
    emitf(out, ".sc_copyb:");
    emitf(out, "    mov al, [rsi]");
    emitf(out, "    mov [rdi], al");
    emitf(out, "    inc rsi");
    emitf(out, "    inc rdi");
    emitf(out, "    test al, al");
    emitf(out, "    jnz .sc_copyb");
    emitf(out, ".sc_done:");
    emitf(out, "    mov rax, rbx");
    emitf(out, "    pop r13");
    emitf(out, "    pop r12");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");



    emitf(out, "__rmox_strbuf_ptr:");
        //rotate among 8 * 256-byte buffers to avoid aliasing
    emitf(out, "    mov rax, [rel __rmox_strbuf_i]");
    emitf(out, "    mov rcx, rax");
    emitf(out, "    inc rax");
    emitf(out, "    and rax, 7");
    emitf(out, "    mov [rel __rmox_strbuf_i], rax");
    emitf(out, "    imul rcx, 256");
    emitf(out, "    lea rax, [rel __rmox_strbufs]");
    emitf(out, "    add rax, rcx");
    emitf(out, "    mov byte [rax], 0");
    emitf(out, "    ret");


    emitf(out, "__rmox_fork:");
    emitf(out, "    mov rax, 57");
    emitf(out, "    syscall");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_reserve:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov rcx, [rel __rmox_task_n]");
    emitf(out, "    cmp rcx, 16");
    emitf(out, "    jae .tresv_fail");
    emitf(out, "    mov rbx, rcx");
    emitf(out, "    mov rax, 293");
    emitf(out, "    lea rdi, [rbp-24]");
    emitf(out, "    xor rsi, rsi");
    emitf(out, "    syscall");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .tresv_fail");
    emitf(out, "    mov eax, [rbp-24]");
    emitf(out, "    mov edx, [rbp-20]");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov qword [rcx+rbx*8], 0");
    emitf(out, "    mov [rcx+128+rbx*8], rax");
    emitf(out, "    mov [rcx+256+rbx*8], rdx");
    emitf(out, "    mov rax, rbx");
    emitf(out, "    inc rbx");
    emitf(out, "    mov [rel __rmox_task_n], rbx");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".tresv_fail:");
    emitf(out, "    mov rax, -1");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_set_pid:");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov [rcx+rdi*8], rsi");
    emitf(out, "    xor rax, rax");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_set_val:");
    emitf(out, "    push rbx");
    emitf(out, "    mov rbx, rsi");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+256+rdi*8]");
    emitf(out, "    push rbx");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rsi, rsp");
    emitf(out, "    mov rdx, 8");
    emitf(out, "    syscall");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    xor rax, rax");
    emitf(out, "    ret");

    emitf(out, "__rmox_task_done:");
    emitf(out, "    mov rcx, [rel __rmox_task_n]");
    emitf(out, "    cmp rcx, 16");
    emitf(out, "    jae .td_fail");
    emitf(out, "    lea rbx, [rel __rmox_tasks]");
    emitf(out, "    mov qword [rbx+rcx*8], 0");
    emitf(out, "    mov [rbx+384+rcx*8], rdi");
    emitf(out, "    mov rax, rcx");
    emitf(out, "    inc rcx");
    emitf(out, "    mov [rel __rmox_task_n], rcx");
    emitf(out, "    ret");
    emitf(out, ".td_fail:");
    emitf(out, "    mov rax, -1");
    emitf(out, "    ret");

    emitf(out, "__rmox_await:");
    emitf(out, "    push rbx");
    emitf(out, "    mov rbx, rdi");
    emitf(out, "    cmp rbx, 0");
    emitf(out, "    jl .aw_fail");
    emitf(out, "    cmp rbx, 15");
    emitf(out, "    ja .aw_fail");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+rbx*8]");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .aw_sync");
    emitf(out, "    mov rax, 61");
    emitf(out, "    xor rsi, rsi");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    xor r10, r10");
    emitf(out, "    syscall");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rdi, [rcx+128+rbx*8]");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov qword [rsp], 0");
    emitf(out, "    mov rax, 0");
    emitf(out, "    mov rsi, rsp");
    emitf(out, "    mov rdx, 8");
    emitf(out, "    syscall");
    emitf(out, "    mov rax, [rsp]");
    emitf(out, "    add rsp, 16");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");
    emitf(out, ".aw_sync:");
    emitf(out, "    lea rcx, [rel __rmox_tasks]");
    emitf(out, "    mov rax, [rcx+384+rbx*8]");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");
    emitf(out, ".aw_fail:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    pop rbx");
    emitf(out, "    ret");

    emitf(out, "print:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .print_ret");
    emitf(out, "    mov rsi, rdi");
    emitf(out, "    xor rdx, rdx");
    emitf(out, ".print_len:");
    emitf(out, "    cmp byte [rsi + rdx], 0");
    emitf(out, "    je .print_write");
    emitf(out, "    inc rdx");
    emitf(out, "    jmp .print_len");
    emitf(out, ".print_write:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    syscall");
    emitf(out, ".print_ret:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "input:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 8");
    emitf(out, "    test rdi, rdi");
    emitf(out, "    jz .input_read");
    emitf(out, "    call print");
    emitf(out, ".input_read:");
    emitf(out, "    mov rax, 0");
    emitf(out, "    mov rdi, 0");
    emitf(out, "    lea rsi, [rel __rmox_strbuf]");
    emitf(out, "    mov rdx, 255");
    emitf(out, "    syscall");
    emitf(out, "    cmp rax, 0");
    emitf(out, "    jle .input_empty");
    emitf(out, "    mov rbx, rax");
    emitf(out, "    lea rsi, [rel __rmox_strbuf]");
    emitf(out, "    cmp byte [rsi + rbx - 1], 10");
    emitf(out, "    jne .input_z");
    emitf(out, "    mov byte [rsi + rbx - 1], 0");
    emitf(out, "    dec rbx");
    emitf(out, "    jz .input_z");
    emitf(out, "    cmp byte [rsi + rbx - 1], 13");
    emitf(out, "    jne .input_z");
    emitf(out, "    mov byte [rsi + rbx - 1], 0");
    emitf(out, ".input_z:");
    emitf(out, "    lea rdi, [rel __rmox_strbuf]");
    emitf(out, "    mov byte [rdi + rbx], 0");
    emitf(out, "    lea rax, [rel __rmox_strbuf]");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".input_empty:");
    emitf(out, "    mov byte [rel __rmox_strbuf], 0");
    emitf(out, "    lea rax, [rel __rmox_strbuf]");
    emitf(out, "    add rsp, 8");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "input_int:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    xor rdi, rdi");
    emitf(out, "    call input");
    emitf(out, "    mov rsi, rax");
    emitf(out, "    xor rax, rax");
    emitf(out, "    xor r8, r8");
    emitf(out, "    cmp byte [rsi], 45");
    emitf(out, "    jne .ii_loop");
    emitf(out, "    mov r8, 1");
    emitf(out, "    inc rsi");
    emitf(out, ".ii_loop:");
    emitf(out, "    movzx rcx, byte [rsi]");
    emitf(out, "    test rcx, rcx");
    emitf(out, "    jz .ii_done");
    emitf(out, "    cmp rcx, 48");
    emitf(out, "    jb .ii_done");
    emitf(out, "    cmp rcx, 57");
    emitf(out, "    ja .ii_done");
    emitf(out, "    imul rax, 10");
    emitf(out, "    sub rcx, 48");
    emitf(out, "    add rax, rcx");
    emitf(out, "    inc rsi");
    emitf(out, "    jmp .ii_loop");
    emitf(out, ".ii_done:");
    emitf(out, "    test r8, r8");
    emitf(out, "    jz .ii_ret");
    emitf(out, "    neg rax");
    emitf(out, ".ii_ret:");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "rand:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    mov rcx, rdi");
    emitf(out, "    mov rax, [rel __rmox_seed]");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .rand_go");
    emitf(out, "    mov rax, 1234567");
    emitf(out, ".rand_go:");
    emitf(out, "    mov rbx, 1103515245");
    emitf(out, "    imul rax, rbx");
    emitf(out, "    add rax, 12345");
    emitf(out, "    mov [rel __rmox_seed], rax");
    emitf(out, "    test rcx, rcx");
    emitf(out, "    jle .rand_zero");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    div rcx");
    emitf(out, "    mov rax, rdx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");
    emitf(out, ".rand_zero:");
    emitf(out, "    xor rax, rax");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");


    emitf(out, "print_char:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    sub rsp, 16");
    emitf(out, "    mov [rbp - 1], dil");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    lea rsi, [rbp - 1]");
    emitf(out, "    mov rdx, 1");
    emitf(out, "    syscall");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    emitf(out, "print_int:");
    emitf(out, "    push rbp");
    emitf(out, "    mov rbp, rsp");
    emitf(out, "    push rbx");
    emitf(out, "    sub rsp, 40");
    emitf(out, "    mov rax, rdi");
    emitf(out, "    lea rsi, [rbp - 40]");
    emitf(out, "    mov byte [rsi], 0");
    emitf(out, "    mov r8, 0");
    emitf(out, "    test rax, rax");
    emitf(out, "    jns .pi_abs");
    emitf(out, "    mov r8, 1");
    emitf(out, "    neg rax");
    emitf(out, ".pi_abs:");
    emitf(out, "    mov rbx, 10");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .pi_loop");
    emitf(out, "    dec rsi");
    emitf(out, "    mov byte [rsi], '0'");
    emitf(out, "    jmp .pi_sign");
    emitf(out, ".pi_loop:");
    emitf(out, "    xor rdx, rdx");
    emitf(out, "    div rbx");
    emitf(out, "    add dl, '0'");
    emitf(out, "    dec rsi");
    emitf(out, "    mov [rsi], dl");
    emitf(out, "    test rax, rax");
    emitf(out, "    jnz .pi_loop");
    emitf(out, ".pi_sign:");
    emitf(out, "    test r8, r8");
    emitf(out, "    jz .pi_write");
    emitf(out, "    dec rsi");
    emitf(out, "    mov byte [rsi], '-'");
    emitf(out, ".pi_write:");
    emitf(out, "    mov rax, 1");
    emitf(out, "    mov rdi, 1");
    emitf(out, "    lea rdx, [rbp - 40]");
    emitf(out, "    sub rdx, rsi");
    emitf(out, "    syscall");
    emitf(out, "    add rsp, 40");
    emitf(out, "    pop rbx");
    emitf(out, "    mov rsp, rbp");
    emitf(out, "    pop rbp");
    emitf(out, "    ret");

    float_emit_runtime(out);

    for (int i = 0; i < mod->func_count; i++)
        emit_func(out, &mod->funcs[i]);

    emitf(out, "");
    emitf(out, "global _start");
    emitf(out, "_start:");
    emitf(out, "    mov qword [rel __rmox_task_n], 0");
    emitf(out, "    call main");
    emitf(out, "    mov rdi, rax");
    emitf(out, "    mov rax, 60");
    emitf(out, "    syscall");


    {
        int any_gen = 0;
        for (int i = 0; i < mod->func_count; i++)
            if (mod->funcs[i].is_gen) any_gen = 1;
        if (any_gen) {
            emitf(out, "");
            emitf(out, "section .bss");
            for (int i = 0; i < mod->func_count; i++) {
                IrFunc *gf = &mod->funcs[i];
                if (!gf->is_gen) continue;
                int save_bytes = gf->n_vregs * 8;
                if (save_bytes < 8) save_bytes = 8;
                emitf(out, "gen_%s_state: resq 1", gf->name);
                emitf(out, "gen_%s_save: resb %d", gf->name, save_bytes);
            }
        }
    }

    emitf(out, "");
    emitf(out, "section .rodata");
    emitf(out, "__rmox_bounds_msg: db \"array index out of bounds\", 10, 0");
    emitf(out, "__rmox_div0_msg: db \"division by zero\", 10, 0");
        //float nan/inf labels live in float_emit_rodata (rmox_float.c)
    float_emit_rodata(out);


    emitf(out, "section .bss");
    emitf(out, "__rmox_strbuf: resb 256");
    emitf(out, "__rmox_strbufs: resb %d", 256 * 8);
    emitf(out, "__rmox_strbuf_i: resq 1");
    emitf(out, "__rmox_catbufs: resb %d", 1024 * 16);
    emitf(out, "__rmox_cat_i: resq 1");
    emitf(out, "__rmox_sret: resq 16");
    emitf(out, "__rmox_seed: resq 1");
    emitf(out, "__rmox_task_n: resq 1");
    emitf(out, "__rmox_cur_wfd: resq 1");
    emitf(out, "__rmox_tasks: resq 64");
    emitf(out, "section .rodata");
    if (mod->string_count > 0) {
        for (int i = 0; i < mod->string_count; i++) {
            const char *s = mod->strings[i] ? mod->strings[i] : "";

            fprintf(out, "str_%d: db ", i);
            int first = 1;
            for (const char *p = s; *p; ) {
                if (p[0] == '\\' && p[1]) {
                    unsigned char outb = 0;
                    int known = 1;
                    switch (p[1]) {
                        case 'n': outb = 10; break;
                        case 't': outb = 9; break;
                        case 'r': outb = 13; break;
                        case '0': outb = 0; break;
                        case '\\': outb = (unsigned char)'\\'; break;
                        case '"': outb = (unsigned char)'"'; break;
                        case '\'': outb = (unsigned char)'\''; break;
                        case 'a': outb = 7; break;
                        case 'b': outb = 8; break;
                        case 'f': outb = 12; break;
                        case 'v': outb = 11; break;
                        default: known = 0; break;
                    }
                    if (!first) fprintf(out, ", ");
                    if (known)
                        fprintf(out, "%u", outb);
                    else
                        fprintf(out, "%u, %u", (unsigned char)p[0], (unsigned char)p[1]);
                    first = 0;
                    p += 2;
                } else if ((unsigned char)*p < 32 || *p == '"') {
                    if (!first) fprintf(out, ", ");
                    fprintf(out, "%u", (unsigned char)*p);
                    first = 0;
                    p++;
                } else {
                    if (!first) fprintf(out, ", ");
                    fprintf(out, "\"");
                    while (*p && *p != '\\' && (unsigned char)*p >= 32 && *p != '"') {
                        fputc(*p, out);
                        p++;
                    }
                    fprintf(out, "\"");
                    first = 0;
                }
            }
            if (first) fprintf(out, "\"\"");
            fprintf(out, ", 0\n");
        }
    }

    fclose(out);
    c->out = NULL;
    return true;
}
