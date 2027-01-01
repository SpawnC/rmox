//encode.c
//x86-64 byte encoder (targets/x86_64 only).
//registered as NcgTarget.encode. Mid-end uses ncg_encode() only.
#include <stdio.h>
#include <string.h>
#include "../../../include/cute/machine.h"

static void emit_rex(NcgBuf *b, int w, int r, int x, int rb) {
    uint8_t rex = 0x40;
    if (w) rex |= 0x08;
    if (r) rex |= 0x04;
    if (x) rex |= 0x02;
    if (rb) rex |= 0x01;
    if (rex != 0x40 || w || r || x || rb)
        ncg_buf_u8(b, (uint8_t)(0x40 | (w ? 8 : 0) | (r ? 4 : 0) | (x ? 2 : 0) | (rb ? 1 : 0)));
}

static void emit_modrm(NcgBuf *b, int mod, int reg, int rm) {
    ncg_buf_u8(b, (uint8_t)(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7)));
}

static void emit_rr(NcgBuf *b, uint8_t opcode, NcgReg dst, NcgReg src, int wide) {
    int r = ncg_reg_is_extended(src);
    int rb = ncg_reg_is_extended(dst);
    emit_rex(b, wide, r, 0, rb);
    ncg_buf_u8(b, opcode);
    emit_modrm(b, 3, ncg_reg_code(src), ncg_reg_code(dst));
}

static void emit_ri_op(NcgBuf *b, int opcode_group, NcgReg dst, int64_t imm, int wide) {
    int rb = ncg_reg_is_extended(dst);
    int imm8 = (imm >= -128 && imm <= 127);
    emit_rex(b, wide, 0, 0, rb);
    if (imm8) {
        ncg_buf_u8(b, 0x83);
        emit_modrm(b, 3, opcode_group, ncg_reg_code(dst));
        ncg_buf_u8(b, (uint8_t)(int8_t)imm);
    } else {
        ncg_buf_u8(b, 0x81);
        emit_modrm(b, 3, opcode_group, ncg_reg_code(dst));
        ncg_buf_i32(b, (int32_t)imm);
    }
}

static void emit_mov_ri(NcgBuf *b, NcgReg dst, int64_t imm) {
    int rb = ncg_reg_is_extended(dst);
    
    emit_rex(b, 1, 0, 0, rb);
    ncg_buf_u8(b, (uint8_t)(0xB8 + ncg_reg_code(dst)));
    ncg_buf_i64(b, imm);
}

static void emit_mov_rr(NcgBuf *b, NcgReg dst, NcgReg src) {
    
    emit_rr(b, 0x89, dst, src, 1);
}

static int emit_jcc(NcgBuf *b, uint8_t cc, int32_t rel32_placeholder) {
    ncg_buf_u8(b, 0x0F);
    ncg_buf_u8(b, (uint8_t)(0x80 + cc));
    size_t at = b->len;
    ncg_buf_i32(b, rel32_placeholder);
    return (int)at;
}

int ncg_x86_encode(NcgBuf *b, const NcgInst *ins) {
    if (!b || !ins) return -1;
    size_t start = b->len;
    NcgReg d = ins->dst;
    NcgReg s = ins->src;

    switch (ins->op) {
        case NCG_OP_NONE:
        case NCG_OP_COMMENT:
        case NCG_OP_LABEL:
            return 0;
        case NCG_OP_SYSCALL:
            //0F 05
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x05);
            break;
        case NCG_OP_RET:
            ncg_buf_u8(b, 0xC3);
            break;
        case NCG_OP_PUSH: {
            int rb = ncg_reg_is_extended(d);
            if (rb) ncg_buf_u8(b, 0x41);
            ncg_buf_u8(b, (uint8_t)(0x50 + ncg_reg_code(d)));
            break;
        }
        case NCG_OP_POP: {
            int rb = ncg_reg_is_extended(d);
            if (rb) ncg_buf_u8(b, 0x41);
            ncg_buf_u8(b, (uint8_t)(0x58 + ncg_reg_code(d)));
            break;
        }
        case NCG_OP_MOV_RR:
            emit_mov_rr(b, d, s);
            break;
        case NCG_OP_MOV_RI:
            emit_mov_ri(b, d, ins->imm);
            break;
        case NCG_OP_ADD_RR:
            emit_rr(b, 0x01, d, s, 1); 
            break;
        case NCG_OP_ADD_RI:
            emit_ri_op(b, 0, d, ins->imm, 1);
            break;
        case NCG_OP_SUB_RR:
            emit_rr(b, 0x29, d, s, 1);
            break;
        case NCG_OP_SUB_RI:
            emit_ri_op(b, 5, d, ins->imm, 1);
            break;
        case NCG_OP_IMUL_RR: {
            
            int r = ncg_reg_is_extended(d);
            int rb = ncg_reg_is_extended(s);
            emit_rex(b, 1, r, 0, rb);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0xAF);
            emit_modrm(b, 3, ncg_reg_code(d), ncg_reg_code(s));
            break;
        }
        case NCG_OP_XOR_RR:
            emit_rr(b, 0x31, d, s, 1);
            break;
        case NCG_OP_AND_RR:
            emit_rr(b, 0x21, d, s, 1);
            break;
        case NCG_OP_OR_RR:
            emit_rr(b, 0x09, d, s, 1);
            break;
        case NCG_OP_CMP_RR:
            emit_rr(b, 0x39, d, s, 1);
            break;
        case NCG_OP_CMP_RI:
            emit_ri_op(b, 7, d, ins->imm, 1);
            break;
        case NCG_OP_TEST_RR:
            emit_rr(b, 0x85, d, s, 1);
            break;
        case NCG_OP_NEG: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xF7);
            emit_modrm(b, 3, 3, ncg_reg_code(d));
            break;
        }
        case NCG_OP_NOT: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xF7);
            emit_modrm(b, 3, 2, ncg_reg_code(d));
            break;
        }
        case NCG_OP_CQO:
            ncg_buf_u8(b, 0x48);
            ncg_buf_u8(b, 0x99);
            break;
        case NCG_OP_SDIV:
        case NCG_OP_SREM: {
            //idiv is tied to rax:rdx, so dst must be rax
            if (d != NCG_REG_RAX || s == NCG_REG_RAX || s == NCG_REG_RDX) return -1;
            ncg_buf_u8(b, 0x48);
            ncg_buf_u8(b, 0x99);
            emit_rex(b, 1, 0, 0, ncg_reg_is_extended(s));
            ncg_buf_u8(b, 0xF7);
            emit_modrm(b, 3, 7, ncg_reg_code(s));
            if (ins->op == NCG_OP_SREM)
                emit_mov_rr(b, NCG_REG_RAX, NCG_REG_RDX);
            break;
        }
        case NCG_OP_UDIV:
        case NCG_OP_UREM: {
            if (d != NCG_REG_RAX || s == NCG_REG_RAX || s == NCG_REG_RDX) return -1;
            //xor edx,edx then div
            ncg_buf_u8(b, 0x48); ncg_buf_u8(b, 0x31); ncg_buf_u8(b, 0xD2);
            emit_rex(b, 1, 0, 0, ncg_reg_is_extended(s));
            ncg_buf_u8(b, 0xF7);
            emit_modrm(b, 3, 6, ncg_reg_code(s));
            if (ins->op == NCG_OP_UREM)
                emit_mov_rr(b, NCG_REG_RAX, NCG_REG_RDX);
            break;
        }
        case NCG_OP_IDIV: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xF7);
            emit_modrm(b, 3, 7, ncg_reg_code(d));
            break;
        }
        case NCG_OP_SHL_RI: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xC1);
            emit_modrm(b, 3, 4, ncg_reg_code(d));
            ncg_buf_u8(b, (uint8_t)(ins->imm & 63));
            break;
        }
        case NCG_OP_SAR_RI: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xC1);
            emit_modrm(b, 3, 7, ncg_reg_code(d));
            ncg_buf_u8(b, (uint8_t)(ins->imm & 63));
            break;
        }
        case NCG_OP_SHR_RI: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xC1);
            emit_modrm(b, 3, 5, ncg_reg_code(d));
            ncg_buf_u8(b, (uint8_t)(ins->imm & 63));
            break;
        }
        case NCG_OP_JMP_REL:
            ncg_buf_u8(b, 0xE9);
            ncg_buf_i32(b, 0);
            break;
        case NCG_OP_CALL_REL:
            ncg_buf_u8(b, 0xE8);
            ncg_buf_i32(b, 0);
            break;
        case NCG_OP_CALL_R: {
            //call r/m64
            //opcode FF /2, ModRM.mod=11 for register
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 0, 0, 0, rb);
            ncg_buf_u8(b, 0xFF);
            emit_modrm(b, 3, 2, ncg_reg_code(d));
            break;
        }
        case NCG_OP_JE_REL: case NCG_OP_JZ_REL:
            emit_jcc(b, 0x4, 0); 
            break;
        case NCG_OP_JNE_REL: case NCG_OP_JNZ_REL:
            emit_jcc(b, 0x5, 0);
            break;
        case NCG_OP_JL_REL:
            emit_jcc(b, 0xC, 0);
            break;
        case NCG_OP_JLE_REL:
            emit_jcc(b, 0xE, 0);
            break;
        case NCG_OP_JG_REL:
            emit_jcc(b, 0xF, 0);
            break;
        case NCG_OP_JP_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x8A); ncg_buf_i32(b, 0); break;
        case NCG_OP_JNP_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x8B); ncg_buf_i32(b, 0); break;
        case NCG_OP_JB_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x82); ncg_buf_i32(b, 0); break;
        case NCG_OP_JBE_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x86); ncg_buf_i32(b, 0); break;
        case NCG_OP_JA_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x87); ncg_buf_i32(b, 0); break;
        case NCG_OP_JAE_REL:
            ncg_buf_u8(b, 0x0F); ncg_buf_u8(b, 0x83); ncg_buf_i32(b, 0); break;
        case NCG_OP_JGE_REL:
            emit_jcc(b, 0xD, 0);
            break;
        case NCG_OP_MOVZX8_RM: {
            //movzx r64, r/m8
            int r = ncg_reg_is_extended(d);
            int rb = ncg_reg_is_extended(ins->base);
            emit_rex(b, 1, r, 0, rb);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0xB6);
            if (ins->disp == 0 && ncg_reg_code(ins->base) != NCG_REG_RBP && ins->base != NCG_REG_R13) {
                emit_modrm(b, 0, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
            } else if (ins->disp >= -128 && ins->disp <= 127) {
                emit_modrm(b, 1, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_u8(b, (uint8_t)(int8_t)ins->disp);
            } else {
                emit_modrm(b, 2, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_i32(b, ins->disp);
            }
            break;
        }
        case NCG_OP_SHL_RC: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xD3);
            emit_modrm(b, 3, 4, ncg_reg_code(d));
            break;
        }
        case NCG_OP_SAR_RC: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xD3);
            emit_modrm(b, 3, 7, ncg_reg_code(d));
            break;
        }
        case NCG_OP_SHR_RC: {
            int rb = ncg_reg_is_extended(d);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0xD3);
            emit_modrm(b, 3, 5, ncg_reg_code(d));
            break;
        }
        case NCG_OP_MOV_RM: {
            
            int r = ncg_reg_is_extended(d);
            int rb = ncg_reg_is_extended(ins->base);
            emit_rex(b, 1, r, 0, rb);
            ncg_buf_u8(b, 0x8B);
            if (ins->disp == 0 && ncg_reg_code(ins->base) != NCG_REG_RBP && ins->base != NCG_REG_R13) {
                emit_modrm(b, 0, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24); 
            } else if (ins->disp >= -128 && ins->disp <= 127) {
                emit_modrm(b, 1, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_u8(b, (uint8_t)(int8_t)ins->disp);
            } else {
                emit_modrm(b, 2, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_i32(b, ins->disp);
            }
            break;
        }
        case NCG_OP_MOV_MR: {
            
            int r = ncg_reg_is_extended(s);
            int rb = ncg_reg_is_extended(ins->base);
            emit_rex(b, 1, r, 0, rb);
            ncg_buf_u8(b, 0x89);
            if (ins->disp == 0 && ncg_reg_code(ins->base) != NCG_REG_RBP && ins->base != NCG_REG_R13) {
                emit_modrm(b, 0, ncg_reg_code(s), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
            } else if (ins->disp >= -128 && ins->disp <= 127) {
                emit_modrm(b, 1, ncg_reg_code(s), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_u8(b, (uint8_t)(int8_t)ins->disp);
            } else {
                emit_modrm(b, 2, ncg_reg_code(s), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_i32(b, ins->disp);
            }
            break;
        }
        case NCG_OP_LEA_RIP: {
            int r = ncg_reg_is_extended(d);
            ncg_buf_u8(b, (uint8_t)(0x48 | (r ? 4 : 0)));
            ncg_buf_u8(b, 0x8D);
            //modrm: mod=00 reg=dst rm=101 (rip-relative)
            ncg_buf_u8(b, (uint8_t)((ncg_reg_code(d) << 3) | 0x5));
            ncg_buf_i32(b, 0);
            break;
        }
        case NCG_OP_LEA: {
            int r = ncg_reg_is_extended(d);
            int rb = ncg_reg_is_extended(ins->base);
            emit_rex(b, 1, r, 0, rb);
            ncg_buf_u8(b, 0x8D);
            if (ins->disp >= -128 && ins->disp <= 127) {
                emit_modrm(b, 1, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_u8(b, (uint8_t)(int8_t)ins->disp);
            } else {
                emit_modrm(b, 2, ncg_reg_code(d), ncg_reg_code(ins->base));
                if (ncg_reg_code(ins->base) == NCG_REG_RSP || ins->base == NCG_REG_R12)
                    ncg_buf_u8(b, 0x24);
                ncg_buf_i32(b, ins->disp);
            }
            break;
        }
        case NCG_OP_CVTSI2SS: {
            //f3 REX.W 0F 2A /r  cvtsi2ss xmm, r/m64
            ncg_buf_u8(b, 0xF3);
            int rb = ncg_reg_is_extended(ins->src);
            emit_rex(b, 1, 0, 0, rb);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x2A);
            int xd = (int)ins->dst & 7;
            emit_modrm(b, 3, xd, ncg_reg_code(ins->src));
            break;
        }
        case NCG_OP_CVTTSS2SI: {
            //f3 REX.W 0F 2C /r
            ncg_buf_u8(b, 0xF3);
            int r = ncg_reg_is_extended(d);
            emit_rex(b, 1, r, 0, 0);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x2C);
            int xs = (int)ins->src & 7;
            emit_modrm(b, 3, ncg_reg_code(d), xs);
            break;
        }
        case NCG_OP_MOVD_XR: {
            ncg_buf_u8(b, 0x66);
            int rb = ncg_reg_is_extended(ins->src);
            if (rb) ncg_buf_u8(b, 0x41);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x6E);
            int xd = (int)ins->dst & 7;
            emit_modrm(b, 3, xd, ncg_reg_code(ins->src));
            break;
        }
        case NCG_OP_MOVD_RX: {
            ncg_buf_u8(b, 0x66);
            int r = ncg_reg_is_extended(d);
            if (r) ncg_buf_u8(b, 0x44);
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x7E);
            int xs = (int)ins->src & 7;
            emit_modrm(b, 3, xs, ncg_reg_code(d));
            break;
        }
        case NCG_OP_ADDSS:
        case NCG_OP_SUBSS:
        case NCG_OP_MULSS:
        case NCG_OP_DIVSS: {
            ncg_buf_u8(b, 0xF3);
            ncg_buf_u8(b, 0x0F);
            uint8_t opb = 0x58;
            if (ins->op == NCG_OP_SUBSS) opb = 0x5C;
            if (ins->op == NCG_OP_MULSS) opb = 0x59;
            if (ins->op == NCG_OP_DIVSS) opb = 0x5E;
            ncg_buf_u8(b, opb);
            int xd = (int)ins->dst & 7;
            int xs = (int)ins->src & 7;
            emit_modrm(b, 3, xd, xs);
            break;
        }
        case NCG_OP_UCOMISS: {
            ncg_buf_u8(b, 0x0F);
            ncg_buf_u8(b, 0x2E);
            int xd = (int)ins->dst & 7;
            int xs = (int)ins->src & 7;
            emit_modrm(b, 3, xd, xs);
            break;
        }
        default:
            fprintf(stderr, "ncg: unhandled opcode %d\n", (int)ins->op);
            return -1;
    }
    return (int)(b->len - start);
}
