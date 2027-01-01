//encode.c
//aarch64 encoder: maps neutral NcgInst ops to real a64 words.
//register ids are x0..x30, 31 is sp or xzr depending on the instruction.
//x16 (ip0) is reserved for this file as a temporary.
#include "../../../include/cute/machine.h"
#include <stdint.h>

#define A64_TMP 16
#define A64_SP 31

static void put_u32(NcgBuf *b, uint32_t w) {
    ncg_buf_u8(b, (uint8_t)(w));
    ncg_buf_u8(b, (uint8_t)(w >> 8));
    ncg_buf_u8(b, (uint8_t)(w >> 16));
    ncg_buf_u8(b, (uint8_t)(w >> 24));
}

static int xn(NcgReg r) {
    int v = (int)r;
    if (v >= 0 && v <= 31) return v;
    return 0;
}

//three register form: base | rm | rn | rd
static void enc_rrr(NcgBuf *b, uint32_t base, int rd, int rn, int rm) {
    put_u32(b, base | ((uint32_t)rm << 16) | ((uint32_t)rn << 5) | (uint32_t)rd);
}

static void enc_mov_rr(NcgBuf *b, int xd, int xm) {
    if (xd == xm) return;
    //orr reads register 31 as xzr, so moves to or from sp use add #0
    if (xd == A64_SP || xm == A64_SP) {
        put_u32(b, 0x91000000u | ((uint32_t)xm << 5) | (uint32_t)xd);
        return;
    }
    enc_rrr(b, 0xAA000000u, xd, 31, xm);
}

//movz or movn start, then movk for the halfwords that differ from the fill
static void enc_mov_imm(NcgBuf *b, int xd, int64_t imm) {
    uint64_t u = (uint64_t)imm;
    int zeros = 0, ones = 0;
    for (int i = 0; i < 4; i++) {
        uint16_t h = (uint16_t)(u >> (i * 16));
        if (h == 0) zeros++;
        if (h == 0xffff) ones++;
    }
    int neg = ones > zeros;
    uint16_t fill = neg ? 0xffff : 0;
    int started = 0;
    for (int i = 0; i < 4; i++) {
        uint16_t h = (uint16_t)(u >> (i * 16));
        if (h == fill) continue;
        uint32_t op = 0xF2800000u;
        uint16_t v = h;
        if (!started) {
            op = neg ? 0x92800000u : 0xD2800000u;
            if (neg) v = (uint16_t)~h;
            started = 1;
        }
        put_u32(b, op | ((uint32_t)i << 21) | ((uint32_t)v << 5) | (uint32_t)xd);
    }
    if (!started)
        put_u32(b, (neg ? 0x92800000u : 0xD2800000u) | (uint32_t)xd);
}

//xd = xn +/- imm, both may be sp
static void enc_addsub_imm(NcgBuf *b, int xd, int rn, int64_t imm, int sub) {
    uint64_t u = (uint64_t)imm;
    if (imm < 0) {
        u = 0 - u;
        sub = !sub;
    }
    if (u < (1u << 24)) {
        uint32_t op = sub ? 0xD1000000u : 0x91000000u;
        uint32_t hi = (uint32_t)(u >> 12);
        uint32_t lo = (uint32_t)(u & 0xfff);
        if (hi) {
            put_u32(b, op | (1u << 22) | (hi << 10) | ((uint32_t)rn << 5) | (uint32_t)xd);
            rn = xd;
        }
        if (lo || !hi)
            put_u32(b, op | (lo << 10) | ((uint32_t)rn << 5) | (uint32_t)xd);
        return;
    }
    enc_mov_imm(b, A64_TMP, (int64_t)u);
    //extended register form: the only register form that accepts sp
    enc_rrr(b, sub ? 0xCB206000u : 0x8B206000u, xd, rn, A64_TMP);
}

static void enc_cmp_imm(NcgBuf *b, int rn, int64_t imm) {
    if (imm >= 0 && imm <= 0xfff) {
        put_u32(b, 0xF100001Fu | ((uint32_t)imm << 10) | ((uint32_t)rn << 5));
        return;
    }
    if (imm < 0 && imm >= -0xfff) {
        put_u32(b, 0xB100001Fu | ((uint32_t)(-imm) << 10) | ((uint32_t)rn << 5));
        return;
    }
    enc_mov_imm(b, A64_TMP, imm);
    enc_rrr(b, 0xEB000000u, 31, rn, A64_TMP);
}

//load or store of 1 or 8 bytes with any signed displacement
static void enc_mem(NcgBuf *b, int load, int size, int xt, int rn, int32_t disp) {
    uint32_t scaled, unscaled;
    if (size == 1) {
        scaled = load ? 0x39400000u : 0x39000000u;
        unscaled = load ? 0x38400000u : 0x38000000u;
    } else {
        scaled = load ? 0xF9400000u : 0xF9000000u;
        unscaled = load ? 0xF8400000u : 0xF8000000u;
    }
    if (disp >= 0 && disp % size == 0 && disp / size <= 0xfff) {
        put_u32(b, scaled | ((uint32_t)(disp / size) << 10) | ((uint32_t)rn << 5) | (uint32_t)xt);
        return;
    }
    //ldur and stur cover the usual frame locals in one instruction
    if (disp >= -256 && disp <= 255) {
        put_u32(b, unscaled | (((uint32_t)disp & 0x1ffu) << 12) | ((uint32_t)rn << 5) | (uint32_t)xt);
        return;
    }
    enc_addsub_imm(b, A64_TMP, rn, disp, 0);
    put_u32(b, scaled | ((uint32_t)A64_TMP << 5) | (uint32_t)xt);
}

static void enc_bcond(NcgBuf *b, int cond) {
    put_u32(b, 0x54000000u | (uint32_t)(cond & 15));
}

//scalar single: base | sm | sn | sd
static void enc_fp(NcgBuf *b, uint32_t base, int sd, int sn, int sm) {
    enc_rrr(b, base, sd, sn, sm);
}

int ncg_aarch64_encode(NcgBuf *b, const NcgInst *ins) {
    if (!b || !ins) return -1;
    int xd = xn(ins->dst), xs = xn(ins->src), xb = xn(ins->base);

    switch (ins->op) {
        case NCG_OP_NONE:
        case NCG_OP_COMMENT:
        case NCG_OP_LABEL:
            return 0;
        case NCG_OP_RET:
            put_u32(b, 0xD65F03C0u);
            return 0;
        case NCG_OP_SYSCALL:
            put_u32(b, 0xD4000001u);
            return 0;
        case NCG_OP_MOV_RR:
            enc_mov_rr(b, xd, xs);
            return 0;
        case NCG_OP_MOV_RI:
            enc_mov_imm(b, xd, ins->imm);
            return 0;
        case NCG_OP_ADD_RR:
            enc_rrr(b, 0x8B000000u, xd, xd, xs);
            return 0;
        case NCG_OP_SUB_RR:
            enc_rrr(b, 0xCB000000u, xd, xd, xs);
            return 0;
        case NCG_OP_AND_RR:
            enc_rrr(b, 0x8A000000u, xd, xd, xs);
            return 0;
        case NCG_OP_OR_RR:
            enc_rrr(b, 0xAA000000u, xd, xd, xs);
            return 0;
        case NCG_OP_XOR_RR:
            enc_rrr(b, 0xCA000000u, xd, xd, xs);
            return 0;
        case NCG_OP_IMUL_RR:
            enc_rrr(b, 0x9B007C00u, xd, xd, xs);
            return 0;
        case NCG_OP_SDIV:
            enc_rrr(b, 0x9AC00C00u, xd, xd, xs);
            return 0;
        case NCG_OP_SREM:
            //sdiv tmp, d, s then msub d, tmp, s, d
            enc_rrr(b, 0x9AC00C00u, A64_TMP, xd, xs);
            enc_rrr(b, 0x9B008000u | ((uint32_t)xd << 10), xd, A64_TMP, xs);
            return 0;
        case NCG_OP_ADD_RI:
            enc_addsub_imm(b, xd, xd, ins->imm, 0);
            return 0;
        case NCG_OP_SUB_RI:
            enc_addsub_imm(b, xd, xd, ins->imm, 1);
            return 0;
        case NCG_OP_CMP_RR:
            enc_rrr(b, 0xEB000000u, 31, xd, xs);
            return 0;
        case NCG_OP_CMP_RI:
            enc_cmp_imm(b, xd, ins->imm);
            return 0;
        case NCG_OP_TEST_RR:
            enc_rrr(b, 0xEA000000u, 31, xd, xs);
            return 0;
        case NCG_OP_NEG:
            enc_rrr(b, 0xCB000000u, xd, 31, xd);
            return 0;
        case NCG_OP_NOT:
            enc_rrr(b, 0xAA200000u, xd, 31, xd);
            return 0;
        case NCG_OP_SHL_RI: {
            uint32_t sh = (uint32_t)(ins->imm & 63);
            uint32_t immr = (64 - sh) & 63, imms = 63 - sh;
            put_u32(b, 0xD3400000u | (immr << 16) | (imms << 10) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        }
        case NCG_OP_SAR_RI:
            put_u32(b, 0x9340FC00u | ((uint32_t)(ins->imm & 63) << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_SHR_RI:
            //lsr xd, xd, #imm
            put_u32(b, 0xD340FC00u | ((uint32_t)(ins->imm & 63) << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_SHL_RC:
            enc_rrr(b, 0x9AC02000u, xd, xd, xs);
            return 0;
        case NCG_OP_SAR_RC:
            enc_rrr(b, 0x9AC02800u, xd, xd, xs);
            return 0;
        case NCG_OP_SHR_RC:
            //lsr xd, xd, xs
            enc_rrr(b, 0x9AC02400u, xd, xd, xs);
            return 0;
        case NCG_OP_PUSH:
            //sp stays 16 aligned; pushing fp saves the frame record with lr
            if (xd == 29)
                put_u32(b, 0xA9BF7BFDu);
            else
                put_u32(b, 0xF81F0FE0u | (uint32_t)xd);
            return 0;
        case NCG_OP_POP:
            if (xd == 29)
                put_u32(b, 0xA8C17BFDu);
            else
                put_u32(b, 0xF84107E0u | (uint32_t)xd);
            return 0;
        case NCG_OP_MOV_RM:
            enc_mem(b, 1, 8, xd, xb, ins->disp);
            return 0;
        case NCG_OP_MOV_MR:
            enc_mem(b, 0, 8, xs, xb, ins->disp);
            return 0;
        case NCG_OP_MOVZX8_RM:
            enc_mem(b, 1, 1, xd, xb, ins->disp);
            return 0;
        case NCG_OP_LEA:
            enc_addsub_imm(b, xd, xb, ins->disp, 0);
            return 0;
        case NCG_OP_LEA_RIP:
            //adrp + add, both immediates are filled by relocations
            put_u32(b, 0x90000000u | (uint32_t)xd);
            put_u32(b, 0x91000000u | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_JMP_REL:
            put_u32(b, 0x14000000u);
            return 0;
        case NCG_OP_CALL_REL:
            put_u32(b, 0x94000000u);
            return 0;
        case NCG_OP_CALL_R:
            put_u32(b, 0xD63F0000u | ((uint32_t)xd << 5));
            return 0;
        //cond codes: eq 0, ne 1, hs 2, lo 3, vs 6, vc 7, hi 8, ls 9, ge a, lt b, gt c, le d
        case NCG_OP_JE_REL: case NCG_OP_JZ_REL:
            enc_bcond(b, 0x0); return 0;
        case NCG_OP_JNE_REL: case NCG_OP_JNZ_REL:
            enc_bcond(b, 0x1); return 0;
        case NCG_OP_JAE_REL:
            enc_bcond(b, 0x2); return 0;
        case NCG_OP_JB_REL:
            enc_bcond(b, 0x3); return 0;
        case NCG_OP_JA_REL:
            enc_bcond(b, 0x8); return 0;
        case NCG_OP_JBE_REL:
            enc_bcond(b, 0x9); return 0;
        case NCG_OP_JGE_REL:
            enc_bcond(b, 0xA); return 0;
        case NCG_OP_JL_REL:
            enc_bcond(b, 0xB); return 0;
        case NCG_OP_JG_REL:
            enc_bcond(b, 0xC); return 0;
        case NCG_OP_JLE_REL:
            enc_bcond(b, 0xD); return 0;
        //fcmp sets v on unordered, which plays the role of the parity flag
        case NCG_OP_JP_REL:
            enc_bcond(b, 0x6); return 0;
        case NCG_OP_JNP_REL:
            enc_bcond(b, 0x7); return 0;
        case NCG_OP_CVTSI2SS:
            put_u32(b, 0x9E220000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_CVTTSS2SI:
            put_u32(b, 0x9E380000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_MOVD_XR:
            put_u32(b, 0x9E670000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_MOVD_RX:
            put_u32(b, 0x9E660000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_ADDSS:
            enc_fp(b, 0x1E202800u, xd, xd, xs);
            return 0;
        case NCG_OP_SUBSS:
            enc_fp(b, 0x1E203800u, xd, xd, xs);
            return 0;
        case NCG_OP_MULSS:
            enc_fp(b, 0x1E200800u, xd, xd, xs);
            return 0;
        case NCG_OP_DIVSS:
            enc_fp(b, 0x1E201800u, xd, xd, xs);
            return 0;
        case NCG_OP_UCOMISS:
            enc_fp(b, 0x1E202000u, 0, xd, xs);
            return 0;
        //x86-only ops mapped for portable tests / shared IR paths
        case NCG_OP_CQO:
            return 0; //nop: sdiv does not need sign-extend into high
        case NCG_OP_IDIV: {
            //x86: rax / src -> rax. a64: sdiv x0, x0, xs (src)
            int xd = 0;
            if (ins->dst >= 0 && (int)ins->dst < 32) xd = (int)ins->dst;
            enc_rrr(b, 0x9AC00C00u, xd, xd, xs);
            return 0;
        }
        case NCG_OP_UDIV: {
            int xd = (ins->dst >= 0 && (int)ins->dst < 32) ? (int)ins->dst : 0;
            enc_rrr(b, 0x9AC00800u, xd, xd, xs); //udiv
            return 0;
        }
        case NCG_OP_UREM: {
            int xd = (ins->dst >= 0 && (int)ins->dst < 32) ? (int)ins->dst : 0;
            //udiv tmp, d, s; msub d, tmp, s, d
            enc_rrr(b, 0x9AC00800u, A64_TMP, xd, xs);
            enc_rrr(b, 0x9B008000u | ((uint32_t)xd << 10), xd, A64_TMP, xs);
            return 0;
        }
        default:
            return -1;
    }
}
