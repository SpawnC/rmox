//constant_folding_overflow.c
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/backend/cute/include/cute/machine.h"

int ncg_constfold_run(NcgInst *insts, int n);

static void check_case(NcgOpcode op, int64_t lhs, int64_t rhs, int rr,
                       int folds, int64_t expected) {
    NcgInst ins[4] = {0};
    int n = 0;
    ins[n++] = (NcgInst){.op=NCG_OP_MOV_RI, .dst=NCG_REG_RAX, .imm=lhs, .size=8};
    if (rr) ins[n++] = (NcgInst){.op=NCG_OP_MOV_RI, .dst=NCG_REG_RCX, .imm=rhs, .size=8};
    int at = n;
    ins[n++] = (NcgInst){.op=op, .dst=NCG_REG_RAX, .src=NCG_REG_RCX, .imm=rhs, .size=8};
    ins[n++] = (NcgInst){.op=NCG_OP_MOV_RR, .dst=NCG_REG_RDX, .src=NCG_REG_RAX, .size=8};
    assert(ncg_constfold_run(ins, n) == n);
    if (folds) {
        assert(ins[at].op == NCG_OP_MOV_RI && ins[at].imm == expected);
        assert(ins[at+1].op == NCG_OP_MOV_RI && ins[at+1].imm == expected);
    } else {
        assert(ins[at].op == op);
        assert(ins[at+1].op == NCG_OP_MOV_RR);
    }
}

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const char *name = argv[1];
    if (strcmp(name, "add_imm") == 0) check_case(NCG_OP_ADD_RI, INT64_MAX, 1, 0, 0, 0);
    else if (strcmp(name, "sub_imm") == 0) check_case(NCG_OP_SUB_RI, INT64_MIN, 1, 0, 0, 0);
    else if (strcmp(name, "add_reg") == 0) check_case(NCG_OP_ADD_RR, INT64_MAX, 1, 1, 0, 0);
    else if (strcmp(name, "sub_reg") == 0) check_case(NCG_OP_SUB_RR, INT64_MIN, 1, 1, 0, 0);
    else if (strcmp(name, "mul_reg") == 0) check_case(NCG_OP_IMUL_RR, INT64_MAX, 2, 1, 0, 0);
    else if (strcmp(name, "neg") == 0) check_case(NCG_OP_NEG, INT64_MIN, 0, 0, 0, 0);
    else if (strcmp(name, "shl_overflow") == 0) check_case(NCG_OP_SHL_RI, INT64_MAX, 1, 0, 0, 0);
    else if (strcmp(name, "shl_negative") == 0) check_case(NCG_OP_SHL_RI, -1, 1, 0, 0, 0);
    else if (strcmp(name, "normal") == 0) {
        check_case(NCG_OP_ADD_RI, 20, 22, 0, 1, 42);
        check_case(NCG_OP_SUB_RI, 44, 2, 0, 1, 42);
        check_case(NCG_OP_ADD_RR, 20, 22, 1, 1, 42);
        check_case(NCG_OP_SUB_RR, 44, 2, 1, 1, 42);
        check_case(NCG_OP_IMUL_RR, 6, 7, 1, 1, 42);
        check_case(NCG_OP_NEG, -42, 0, 0, 1, 42);
        check_case(NCG_OP_SHL_RI, 21, 1, 0, 1, 42);
    } else return 2;
    puts("pass");
    return 0;
}
