//lower_binop.c
#include "../../compiler.h"
#include "../../ir.h"
#include "../priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

int lower_expr_binop(Compiler *c, IrModule *m, IrFunc *f, AstNode *node) {
    if (!node) return new_vreg(f);
    switch (node->kind) {
        case AST_BINARY: {
            TokenType op = node->as.binary.op;

            if (op == TOK_AND) {
                //value is always 0 or 1

                int dst = new_vreg(f);
                int falsy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_JZ, -1, L, -1, falsy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                int one = new_vreg(f);
                func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                //dst = R != 0 ? 1 : 0

                {
                    int z = new_label();
                    int e2 = new_label();
                    func_emit(f, IR_JZ, -1, R, -1, z, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                    func_emit(f, IR_JMP, -1, -1, -1, e2, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, z, NULL);
                    func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, e2, NULL);
                }
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, falsy, NULL);
                func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }
            if (op == TOK_OR) {
                //value is always 0 or 1

                int dst = new_vreg(f);
                int truthy = new_label();
                int end = new_label();
                int L = lower_expr(c, m, f, node->as.binary.left);
                func_emit(f, IR_JNZ, -1, L, -1, truthy, NULL);
                int R = lower_expr(c, m, f, node->as.binary.right);
                {
                    int z = new_label();
                    int e2 = new_label();
                    int one = new_vreg(f);
                    func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                    func_emit(f, IR_JZ, -1, R, -1, z, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                    func_emit(f, IR_JMP, -1, -1, -1, e2, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, z, NULL);
                    func_emit(f, IR_IMM, dst, -1, -1, 0, NULL);
                    func_emit(f, IR_LABEL, -1, -1, -1, e2, NULL);
                }
                func_emit(f, IR_JMP, -1, -1, -1, end, NULL);
                func_emit(f, IR_LABEL, -1, -1, -1, truthy, NULL);
                {
                    int one = new_vreg(f);
                    func_emit(f, IR_IMM, one, -1, -1, 1, NULL);
                    func_emit(f, IR_COPY, dst, one, -1, 0, NULL);
                }
                func_emit(f, IR_LABEL, -1, -1, -1, end, NULL);
                return dst;
            }

            if ((op == TOK_PLUS || op == TOK_MINUS) &&
                node->as.binary.left && node->as.binary.left->type &&
                node->as.binary.left->type->kind == TYPE_PTR) {
                int ptr = lower_expr(c, m, f, node->as.binary.left);
                int idx = lower_expr(c, m, f, node->as.binary.right);
                int eight = new_vreg(f);
                int off = new_vreg(f);
                int dst = new_vreg(f);
                func_emit(f, IR_IMM, eight, -1, -1, 8, NULL);
                func_emit(f, IR_MUL, off, idx, eight, 0, NULL);
                func_emit(f, op == TOK_PLUS ? IR_ADD : IR_SUB, dst, ptr, off, 0, NULL);
                return dst;
            }

            if (node->as.binary.left && node->as.binary.right &&
                node->as.binary.left->kind == AST_INT_LIT &&
                node->as.binary.right->kind == AST_INT_LIT) {
                int64_t a = node->as.binary.left->as.int_val;
                int64_t b = node->as.binary.right->as.int_val;
                int64_t r = 0;
                int ok = 1;
                switch (op) {
                    case TOK_PLUS:  r = a + b; break;
                    case TOK_MINUS: r = a - b; break;
                    case TOK_STAR:  r = a * b; break;
                    case TOK_SLASH:
                        if (b == 0) ok = 0;
                        else if (a == INT64_MIN && b == -1) r = INT64_MIN;
                        else r = a / b;
                        break;
                    case TOK_PERCENT:
                        if (b == 0) ok = 0;
                        else if (a == INT64_MIN && b == -1) r = 0;
                        else r = a % b;
                        break;
                    case TOK_EQEQ: r = (a == b); break;
                    case TOK_NEQ:  r = (a != b); break;
                    case TOK_LT:   r = (a < b); break;
                    case TOK_LTE:  r = (a <= b); break;
                    case TOK_GT:   r = (a > b); break;
                    case TOK_GTE:  r = (a >= b); break;
                    case TOK_AND:  r = (a && b) ? 1 : 0; break;
                    case TOK_OR:   r = (a || b) ? 1 : 0; break;
                    case TOK_AMP:  r = a & b; break;
                    case TOK_PIPE: r = a | b; break;
                    case TOK_CARET:
                    case TOK_CARET_BIT: r = a ^ b; break;
                    case TOK_LSHIFT:
                        if (b < 0 || b >= 64) ok = 0;
                        else r = (int64_t)((uint64_t)a << (unsigned)b);
                        break;
                    case TOK_RSHIFT:
                        if (b < 0 || b >= 64) ok = 0;
                        else r = a >> b;
                        break;
                    default: ok = 0; break;
                }
                if (ok) {
                    int dst = new_vreg(f);
                    func_emit(f, IR_IMM, dst, -1, -1, r, NULL);
                    return dst;
                }
            }
                        //float arithmetic / compare
            {
                Type *lt = node->as.binary.left ? node->as.binary.left->type : NULL;
                Type *rt = node->as.binary.right ? node->as.binary.right->type : NULL;
                Type *nt = node->type;
                int lf = lt && (lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE);
                int rf = rt && (rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE);
                int nf = nt && (nt->kind == TYPE_FLOAT || nt->kind == TYPE_DOUBLE ||
                               nt->kind == TYPE_BOOL);
                if (lf || rf || (nf && (lf || rf))) {
                                        //const fold float op float
                    if (node->as.binary.left && node->as.binary.right &&
                        (node->as.binary.left->kind == AST_FLOAT_LIT ||
                         node->as.binary.left->kind == AST_INT_LIT) &&
                        (node->as.binary.right->kind == AST_FLOAT_LIT ||
                         node->as.binary.right->kind == AST_INT_LIT)) {
                        double a = node->as.binary.left->kind == AST_FLOAT_LIT
                            ? node->as.binary.left->as.float_val
                            : (double)node->as.binary.left->as.int_val;
                        double b = node->as.binary.right->kind == AST_FLOAT_LIT
                            ? node->as.binary.right->as.float_val
                            : (double)node->as.binary.right->as.int_val;
                        int is_cmp = 0;
                        double r = 0;
                        int ok = 1;
                        switch (op) {
                            case TOK_PLUS: r = a + b; break;
                            case TOK_MINUS: r = a - b; break;
                            case TOK_STAR: r = a * b; break;
                            case TOK_SLASH:
                                if (b == 0.0) ok = 0;
                                else r = a / b;
                                break;
                            case TOK_EQEQ: is_cmp = 1; r = (a == b); break;
                            case TOK_NEQ:  is_cmp = 1; r = (a != b); break;
                            case TOK_LT:   is_cmp = 1; r = (a < b); break;
                            case TOK_LTE:  is_cmp = 1; r = (a <= b); break;
                            case TOK_GT:   is_cmp = 1; r = (a > b); break;
                            case TOK_GTE:  is_cmp = 1; r = (a >= b); break;
                            default: ok = 0; break;
                        }
                        if (ok) {
                            int dst = new_vreg(f);
                            if (is_cmp)
                                func_emit(f, IR_IMM, dst, -1, -1, (int64_t)r, NULL);
                            else {
                                uint32_t bits = float_bits_from_f64(r);
                                func_emit(f, IR_FIMM, dst, -1, -1, (int64_t)(uint64_t)bits, NULL);
                            }
                            return dst;
                        }
                    }
                    int L = lower_expr(c, m, f, node->as.binary.left);
                    int R = lower_expr(c, m, f, node->as.binary.right);
                    if (lt && !(lt->kind == TYPE_FLOAT || lt->kind == TYPE_DOUBLE)) {
                        int t = new_vreg(f);
                        func_emit(f, IR_I2F, t, L, -1, 0, NULL);
                        L = t;
                    }
                    if (rt && !(rt->kind == TYPE_FLOAT || rt->kind == TYPE_DOUBLE)) {
                        int t = new_vreg(f);
                        func_emit(f, IR_I2F, t, R, -1, 0, NULL);
                        R = t;
                    }
                    int dst = new_vreg(f);
                    IrOp iop = IR_FADD;
                    switch (op) {
                        case TOK_PLUS:  iop = IR_FADD; break;
                        case TOK_MINUS: iop = IR_FSUB; break;
                        case TOK_STAR:  iop = IR_FMUL; break;
                        case TOK_SLASH: iop = IR_FDIV; break;
                        case TOK_EQEQ:  iop = IR_FCMPEQ; break;
                        case TOK_NEQ:   iop = IR_FCMPNE; break;
                        case TOK_LT:    iop = IR_FCMPLT; break;
                        case TOK_LTE:   iop = IR_FCMPLE; break;
                        case TOK_GT:    iop = IR_FCMPGT; break;
                        case TOK_GTE:   iop = IR_FCMPGE; break;
                        default: iop = IR_FADD; break;
                    }
                    func_emit(f, iop, dst, L, R, 0, NULL);
                    return dst;
                }
            }
                        //string compare by contents, not pointers
            {
            Type *slt = node->as.binary.left ? node->as.binary.left->type : NULL;
            Type *srt = node->as.binary.right ? node->as.binary.right->type : NULL;
            if (op == TOK_PLUS &&
                slt && srt && slt->kind == TYPE_STRING && srt->kind == TYPE_STRING) {
                int L = lower_expr(c, m, f, node->as.binary.left);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_ARG, -1, L, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, R, -1, 1, NULL);
                int dst = new_vreg(f);
                func_emit(f, IR_CALL, dst, -1, -1, 2, "str_concat");
                return dst;
            }
            if ((op == TOK_EQEQ || op == TOK_NEQ) &&
                slt && srt && slt->kind == TYPE_STRING && srt->kind == TYPE_STRING) {
                int L = lower_expr(c, m, f, node->as.binary.left);
                int R = lower_expr(c, m, f, node->as.binary.right);
                func_emit(f, IR_ARG, -1, L, -1, 0, NULL);
                func_emit(f, IR_ARG, -1, R, -1, 1, NULL);
                int cmp = new_vreg(f);
                func_emit(f, IR_CALL, cmp, -1, -1, 2, "strcmp");
                int dst = new_vreg(f);
                int zero = new_vreg(f);
                func_emit(f, IR_IMM, zero, -1, -1, 0, NULL);
                func_emit(f, op == TOK_EQEQ ? IR_CMPEQ : IR_CMPNE, dst, cmp, zero, 0, NULL);
                return dst;
            }
            }
            int L = lower_expr(c, m, f, node->as.binary.left);
            int R = lower_expr(c, m, f, node->as.binary.right);
            int dst = new_vreg(f);
            IrOp iop = IR_ADD;
            switch (op) {
                case TOK_PLUS:  iop = IR_ADD; break;
                case TOK_MINUS: iop = IR_SUB; break;
                case TOK_STAR:  iop = IR_MUL; break;
                case TOK_SLASH: iop = IR_DIV; break;
                case TOK_PERCENT: iop = IR_MOD; break;
                case TOK_LSHIFT: iop = IR_SHL; break;
                case TOK_RSHIFT: iop = IR_SHR; break;
                case TOK_EQEQ:  iop = IR_CMPEQ; break;
                case TOK_NEQ:   iop = IR_CMPNE; break;
                case TOK_LT:    iop = IR_CMPLT; break;
                case TOK_LTE:   iop = IR_CMPLE; break;
                case TOK_GT:    iop = IR_CMPGT; break;
                case TOK_GTE:   iop = IR_CMPGE; break;
                case TOK_AND:   iop = IR_AND; break;
                case TOK_OR:    iop = IR_OR; break;
                case TOK_AMP:   iop = IR_BAND; break;
                case TOK_PIPE:  iop = IR_BOR; break;
                case TOK_CARET: case TOK_CARET_BIT: iop = IR_BXOR; break;
                default: iop = IR_ADD; break;
            }
            //imm=1 => unsigned cmp/div/mod/shr when either side is unsigned int
            Type *lt = node->as.binary.left ? node->as.binary.left->type : NULL;
            Type *rt = node->as.binary.right ? node->as.binary.right->type : NULL;
            Type *rest = node->type;
            int un = 0;
            if ((lt && lt->kind == TYPE_INT && lt->is_unsigned) ||
                (rt && rt->kind == TYPE_INT && rt->is_unsigned) ||
                (rest && rest->kind == TYPE_INT && rest->is_unsigned))
                un = 1;
            int need_u = (iop == IR_DIV || iop == IR_MOD || iop == IR_SHR ||
                          iop == IR_CMPLT || iop == IR_CMPLE ||
                          iop == IR_CMPGT || iop == IR_CMPGE);
            func_emit(f, iop, dst, L, R, need_u ? un : 0, NULL);
            //wrap intermediate result to expression type width when known
            if (rest && (rest->kind == TYPE_INT || rest->kind == TYPE_CHAR || rest->kind == TYPE_BOOL))
                dst = coerce_value(f, dst, rest, rest);
            return dst;
        }
    default:
        return -1;
    }
}
