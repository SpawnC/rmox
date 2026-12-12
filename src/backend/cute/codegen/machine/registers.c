//registers.c
#include "../../include/cute/machine.h"

int ncg_reg_code(NcgReg r) {
    switch (r) {
        case NCG_REG_RAX: return 0;
        case NCG_REG_RCX: return 1;
        case NCG_REG_RDX: return 2;
        case NCG_REG_RBX: return 3;
        case NCG_REG_RSP: return 4;
        case NCG_REG_RBP: return 5;
        case NCG_REG_RSI: return 6;
        case NCG_REG_RDI: return 7;
        case NCG_REG_R8:  return 0;
        case NCG_REG_R9:  return 1;
        case NCG_REG_R10: return 2;
        case NCG_REG_R11: return 3;
        case NCG_REG_R12: return 4;
        case NCG_REG_R13: return 5;
        case NCG_REG_R14: return 6;
        case NCG_REG_R15: return 7;
        default: return 0;
    }
}

int ncg_reg_is_extended(NcgReg r) {
    return r >= NCG_REG_R8 && r <= NCG_REG_R15;
}

int ncg_reg_is_callee_saved(NcgReg r) {
    return r == NCG_REG_RBX || r == NCG_REG_RBP ||
           r == NCG_REG_R12 || r == NCG_REG_R13 ||
           r == NCG_REG_R14 || r == NCG_REG_R15;
}

int ncg_reg_is_caller_saved(NcgReg r) {
    return r == NCG_REG_RAX || r == NCG_REG_RCX || r == NCG_REG_RDX ||
           r == NCG_REG_RSI || r == NCG_REG_RDI ||
           r == NCG_REG_R8 || r == NCG_REG_R9 ||
           r == NCG_REG_R10 || r == NCG_REG_R11;
}

const char *ncg_reg_name(NcgReg r) {
    switch (r) {
        case NCG_REG_RAX: return "rax";
        case NCG_REG_RCX: return "rcx";
        case NCG_REG_RDX: return "rdx";
        case NCG_REG_RBX: return "rbx";
        case NCG_REG_RSP: return "rsp";
        case NCG_REG_RBP: return "rbp";
        case NCG_REG_RSI: return "rsi";
        case NCG_REG_RDI: return "rdi";
        case NCG_REG_R8: return "r8";
        case NCG_REG_R9: return "r9";
        case NCG_REG_R10: return "r10";
        case NCG_REG_R11: return "r11";
        case NCG_REG_R12: return "r12";
        case NCG_REG_R13: return "r13";
        case NCG_REG_R14: return "r14";
        case NCG_REG_R15: return "r15";
        default: return "reg?";
    }
}
