//encode.c
//
// AArch64 (ARM64) encoder for NcgInst.
// Phys regs: NcgReg index maps to Xn (RAX->X0 ... R15->X15),
// AArch64 encoder.
// Maps NcgInst to real A64 opcodes (not an x86 byte translator).
// SP=31 FP=29 LR=30. LEA_RIP -> ADRP+ADD. CALL_REL -> BL. CALL_R -> BLR.
//
#include "../../../include/cute/machine.h"
#include <stdint.h>

static void put_u32(NcgBuf *b, uint32_t w) {
    ncg_buf_u8(b, (uint8_t)(w));
    ncg_buf_u8(b, (uint8_t)(w >> 8));
    ncg_buf_u8(b, (uint8_t)(w >> 16));
    ncg_buf_u8(b, (uint8_t)(w >> 24));
}

static int xn(NcgReg r) {
    //
    // AArch64 phys index is the NcgReg integer value for this target.
    // r_sp/r_fp are 31/29; do NOT map enum RSP/RBP (4/5) or x4/x5 break.
    //
    int v = (int)r;
    if (v >= 0 && v <= 31) return v;
    return 0;
}

// MOV Xd, Xm  => ORR Xd, XZR, Xm
// SP (31) is not a normal GPR in ORR/Rm: use ADD Xd, SP, #0 / ADD SP, Xm, #0
static void enc_mov_rr(NcgBuf *b, int xd, int xm) {
    if (xm == 31 && xd != 31) {
        // MOV Xd, SP  => ADD Xd, SP, #0
        put_u32(b, 0x910003E0u | (uint32_t)xd);
        return;
    }
    if (xd == 31 && xm != 31) {
        // MOV SP, Xm  => ADD SP, Xm, #0
        put_u32(b, 0x9100001Fu | ((uint32_t)xm << 5));
        return;
    }
    if (xd == 31 && xm == 31) {
        put_u32(b, 0xD503201Fu); // NOP
        return;
    }
    put_u32(b, 0xAA0003E0u | ((uint32_t)xm << 16) | (uint32_t)xd);
}

// MOVZ Xd, imm16, lsl #shift (shift 0/16/32/48)
static void enc_movz(NcgBuf *b, int xd, uint16_t imm, int shift_hw) {
    put_u32(b, 0xD2800000u | ((uint32_t)(shift_hw & 3) << 21) |
                    ((uint32_t)imm << 5) | (uint32_t)xd);
}

static void enc_movk(NcgBuf *b, int xd, uint16_t imm, int shift_hw) {
    put_u32(b, 0xF2800000u | ((uint32_t)(shift_hw & 3) << 21) |
                    ((uint32_t)imm << 5) | (uint32_t)xd);
}

static void enc_mov_imm(NcgBuf *b, int xd, int64_t imm) {
    uint64_t u = (uint64_t)imm;
    enc_movz(b, xd, (uint16_t)(u & 0xffff), 0);
    if ((u >> 16) != 0) enc_movk(b, xd, (uint16_t)((u >> 16) & 0xffff), 1);
    if ((u >> 32) != 0) enc_movk(b, xd, (uint16_t)((u >> 32) & 0xffff), 2);
    if ((u >> 48) != 0) enc_movk(b, xd, (uint16_t)((u >> 48) & 0xffff), 3);
}

static void enc_add_rr(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x8B000000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

static void enc_sub_rr(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0xCB000000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

static void enc_add_imm(NcgBuf *b, int xd, int xn, uint32_t imm) {
    // imm12; if larger, synthesize via scratch x16 (IP0)
    if (imm <= 0xfffu) {
        put_u32(b, 0x91000000u | (imm << 10) | ((uint32_t)xn << 5) | (uint32_t)xd);
        return;
    }
    enc_mov_imm(b, 16, (int64_t)imm);
    enc_add_rr(b, xd, xn, 16);
}

static void enc_sub_imm(NcgBuf *b, int xd, int xn, uint32_t imm) {
    if (imm <= 0xfffu) {
        put_u32(b, 0xD1000000u | (imm << 10) | ((uint32_t)xn << 5) | (uint32_t)xd);
        return;
    }
    enc_mov_imm(b, 16, (int64_t)imm);
    enc_sub_rr(b, xd, xn, 16);
}

static void enc_and_rr(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x8A000000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

static void enc_orr_rr(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0xAA000000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

static void enc_eor_rr(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0xCA000000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// SUBS XZR, Xn, Xm  (cmp)
static void enc_cmp_rr(NcgBuf *b, int xn, int xm) {
    put_u32(b, 0xEB00001Fu | ((uint32_t)xm << 16) | ((uint32_t)xn << 5));
}

static void enc_cmp_imm(NcgBuf *b, int xn, uint32_t imm) {
    if (imm <= 0xfffu) {
        put_u32(b, 0xF100001Fu | (imm << 10) | ((uint32_t)xn << 5));
        return;
    }
    enc_mov_imm(b, 16, (int64_t)imm);
    enc_cmp_rr(b, xn, 16);
}

// MUL Xd, Xn, Xm
static void enc_mul(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x9B007C00u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// SDIV
static void enc_sdiv(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x9AC00C00u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// LSL immediate
static void enc_lsl_imm(NcgBuf *b, int xd, int xn, int sh) {
    sh &= 63;
    // UBFM alias LSL: 0xD3400000 pattern
    uint32_t imms = (uint32_t)(63 - sh);
    uint32_t immr = (uint32_t)((-sh) & 63);
    put_u32(b, 0xD3400000u | (immr << 16) | (imms << 10) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// ASR immediate
static void enc_asr_imm(NcgBuf *b, int xd, int xn, int sh) {
    sh &= 63;
    put_u32(b, 0x9340FC00u | ((uint32_t)sh << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// NEG Xd, Xm => SUB Xd, XZR, Xm
static void enc_neg(NcgBuf *b, int xd, int xm) {
    put_u32(b, 0xCB0003E0u | ((uint32_t)xm << 16) | (uint32_t)xd);
}

// MVN Xd, Xm => ORN Xd, XZR, Xm
static void enc_not(NcgBuf *b, int xd, int xm) {
    put_u32(b, 0xAA2003E0u | ((uint32_t)xm << 16) | (uint32_t)xd);
}

// LDR Xt, [Xn, #imm]
static void enc_ldr(NcgBuf *b, int xt, int xn, int32_t imm) {
    if (imm % 8 == 0 && imm >= 0 && (imm / 8) <= 0xfff) {
        put_u32(b, 0xF9400000u | ((uint32_t)(imm / 8) << 10) | ((uint32_t)xn << 5) | (uint32_t)xt);
        return;
    }
    // fallback: add to x16 then ldr [x16]
    if (imm >= 0) {
        enc_add_imm(b, 16, xn, (uint32_t)imm);
    } else {
        enc_sub_imm(b, 16, xn, (uint32_t)(-imm));
    }
    put_u32(b, 0xF9400000u | ((uint32_t)16 << 5) | (uint32_t)xt);
}

static void enc_str(NcgBuf *b, int xt, int xn, int32_t imm) {
    if (imm % 8 == 0 && imm >= 0 && (imm / 8) <= 0xfff) {
        put_u32(b, 0xF9000000u | ((uint32_t)(imm / 8) << 10) | ((uint32_t)xn << 5) | (uint32_t)xt);
        return;
    }
    if (imm >= 0) enc_add_imm(b, 16, xn, (uint32_t)imm);
    else enc_sub_imm(b, 16, xn, (uint32_t)(-imm));
    put_u32(b, 0xF9000000u | ((uint32_t)16 << 5) | (uint32_t)xt);
}


// ADRP Xd, #0 (imm21=0) — page of PC; linker fills R_AARCH64_ADR_PREL_PG_HI21
static void enc_adrp(NcgBuf *b, int xd) {
    put_u32(b, 0x90000000u | (uint32_t)xd);
}

// ADD Xd, Xn, #0 (imm12=0) — low 12 of address; R_AARCH64_ADD_ABS_LO12_NC
static void enc_add_lo12(NcgBuf *b, int xd, int xn) {
    put_u32(b, 0x91000000u | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// LSLV Xd, Xn, Xm
static void enc_lslv(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x9AC02000u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// ASRV Xd, Xn, Xm
static void enc_asrv(NcgBuf *b, int xd, int xn, int xm) {
    put_u32(b, 0x9AC02800u | ((uint32_t)xm << 16) | ((uint32_t)xn << 5) | (uint32_t)xd);
}

// B #0 placeholder (imm26 = 0)
static void enc_b(NcgBuf *b) {
    put_u32(b, 0x14000000u);
}

// B.cond #0  — cond in bits 3:0
static void enc_bcond(NcgBuf *b, int cond) {
    put_u32(b, 0x54000000u | (uint32_t)(cond & 15));
}

// BL #0
static void enc_bl(NcgBuf *b) {
    put_u32(b, 0x94000000u);
}

// BR Xn
static void enc_br(NcgBuf *b, int xn) {
    put_u32(b, 0xD61F0000u | ((uint32_t)xn << 5));
}

// RET (BR X30)
static void enc_ret(NcgBuf *b) {
    put_u32(b, 0xD65F03C0u);
}

// SVC #0
static void enc_svc(NcgBuf *b) {
    put_u32(b, 0xD4000001u);
}

int ncg_aarch64_encode(NcgBuf *b, const NcgInst *ins) {
    if (!b || !ins) return -1;
    NcgReg d = ins->dst;
    NcgReg s = ins->src;
    int xd = xn(d), xs = xn(s), xb = xn(ins->base);

    switch (ins->op) {
        case NCG_OP_NONE:
        case NCG_OP_COMMENT:
        case NCG_OP_LABEL:
            return 0;
        case NCG_OP_RET:
            enc_ret(b);
            return 0;
        case NCG_OP_SYSCALL:
            enc_svc(b);
            return 0;
        case NCG_OP_MOV_RR:
            enc_mov_rr(b, xd, xs);
            return 0;
        case NCG_OP_MOV_RI:
            enc_mov_imm(b, xd, ins->imm);
            return 0;
        case NCG_OP_ADD_RR:
            enc_add_rr(b, xd, xd, xs); // dst += src  (x86 form was dst,src with dst as left)
            // x86 ADD_RR: dst = dst + src, encode uses dst as both
            return 0;
        case NCG_OP_ADD_RI:
            enc_add_imm(b, xd, xd, (uint32_t)ins->imm);
            return 0;
        case NCG_OP_SUB_RR:
            enc_sub_rr(b, xd, xd, xs);
            return 0;
        case NCG_OP_SUB_RI:
            enc_sub_imm(b, xd, xd, (uint32_t)ins->imm);
            return 0;
        case NCG_OP_IMUL_RR:
            enc_mul(b, xd, xd, xs);
            return 0;
        case NCG_OP_AND_RR:
            enc_and_rr(b, xd, xd, xs);
            return 0;
        case NCG_OP_OR_RR:
            enc_orr_rr(b, xd, xd, xs);
            return 0;
        case NCG_OP_XOR_RR:
            enc_eor_rr(b, xd, xd, xs);
            return 0;
        case NCG_OP_CMP_RR:
            enc_cmp_rr(b, xd, xs);
            return 0;
        case NCG_OP_CMP_RI:
            enc_cmp_imm(b, xd, (uint32_t)ins->imm);
            return 0;
        case NCG_OP_TEST_RR:
            // ANDS XZR, Xn, Xm
            put_u32(b, 0xEA00001Fu | ((uint32_t)xs << 16) | ((uint32_t)xd << 5));
            return 0;
        case NCG_OP_NEG:
            enc_neg(b, xd, xd);
            return 0;
        case NCG_OP_NOT:
            enc_not(b, xd, xd);
            return 0;
        case NCG_OP_SHL_RI:
            enc_lsl_imm(b, xd, xd, (int)ins->imm);
            return 0;
        case NCG_OP_SAR_RI:
            enc_asr_imm(b, xd, xd, (int)ins->imm);
            return 0;
        case NCG_OP_IDIV:
            // SDIV Xd, Xd, Xm — quot = dividend / divisor
            // lower sets dst=dividend reg, src=divisor reg
            enc_sdiv(b, xd, xd, xs);
            return 0;
        case NCG_OP_CQO:
            // x86 sign-extend; unused on a64 path
            put_u32(b, 0xD503201Fu); // NOP
            return 0;
        case NCG_OP_PUSH: {
            //
            // Frame push: always 16-byte slot. When saving FP (x29),
            // also save LR (x30) so recursive BL does not lose return addr.
            //
            int r = xn(d);
            enc_sub_imm(b, 31, 31, 16);
            enc_str(b, r, 31, 0);
            if (r == 29)
                enc_str(b, 30, 31, 8);
            return 0;
        }
        case NCG_OP_POP: {
            int r = xn(d);
            if (r == 29)
                enc_ldr(b, 30, 31, 8);
            enc_ldr(b, r, 31, 0);
            enc_add_imm(b, 31, 31, 16);
            return 0;
        }
        case NCG_OP_MOV_RM:
            enc_ldr(b, xd, xb, ins->disp);
            return 0;
        case NCG_OP_MOV_MR:
            enc_str(b, xs, xb, ins->disp);
            return 0;
        case NCG_OP_LEA:
            // ADD Xd, Xn, #disp
            if (ins->disp >= 0)
                enc_add_imm(b, xd, xb, (uint32_t)ins->disp);
            else
                enc_sub_imm(b, xd, xb, (uint32_t)(-ins->disp));
            return 0;
        case NCG_OP_LEA_RIP:
            // PC-relative symbol address: ADRP Xd, page; ADD Xd, Xd, #lo12
            enc_adrp(b, xd);
            enc_add_lo12(b, xd, xd);
            return 0;
        case NCG_OP_JMP_REL:
            enc_b(b);
            return 0;
        case NCG_OP_CALL_REL:
            enc_bl(b);
            return 0;
        case NCG_OP_CALL_R:
            // BLR Xn — must set LR for return
            put_u32(b, 0xD63F0000u | ((uint32_t)xd << 5));
            return 0;
        // condition codes: EQ=0 NE=1 CS=2 CC=3 MI=4 PL=5 VS=6 VC=7
        // HI=8 LS=9 GE=A LT=B GT=C LE=D
        case NCG_OP_JE_REL: case NCG_OP_JZ_REL:
            enc_bcond(b, 0); return 0;
        case NCG_OP_JNE_REL: case NCG_OP_JNZ_REL:
            enc_bcond(b, 1); return 0;
        case NCG_OP_JB_REL:
            enc_bcond(b, 3); return 0; // CC / lo
        case NCG_OP_JBE_REL:
            enc_bcond(b, 9); return 0; // LS
        case NCG_OP_JA_REL:
            enc_bcond(b, 8); return 0; // HI
        case NCG_OP_JAE_REL:
            enc_bcond(b, 2); return 0; // CS
        case NCG_OP_JL_REL:
            enc_bcond(b, 0xB); return 0;
        case NCG_OP_JLE_REL:
            enc_bcond(b, 0xD); return 0;
        case NCG_OP_JG_REL:
            enc_bcond(b, 0xC); return 0;
        case NCG_OP_JGE_REL:
            enc_bcond(b, 0xA); return 0;
        case NCG_OP_JP_REL:
        case NCG_OP_JNP_REL:
            // no direct PF; emit B (always) / NOP-ish — use never/always poorly
            enc_bcond(b, 0); return 0;
        case NCG_OP_MOVZX8_RM:
            // LDRB Wt, [Xn, #imm]
            put_u32(b, 0x39400000u | ((uint32_t)(ins->disp & 0xfff) << 10) |
                            ((uint32_t)xb << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_SHL_RC:
            // dst <<= src (variable)
            enc_lslv(b, xd, xd, xs);
            return 0;
        case NCG_OP_SAR_RC:
            enc_asrv(b, xd, xd, xs);
            return 0;
        //
        // FP scalar single (S registers) — map xmm phys index 0..7 to V0..V7
        // NcgInst uses dst/src as NcgReg; for float ops lower uses same enum
        // indices 0..7 meaning xmm0..7 on x86. We treat them as Vd.
        //
        case NCG_OP_CVTSI2SS: {
            // SCVTF Sd, Xn
            put_u32(b, 0x9E220000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        }
        case NCG_OP_CVTTSS2SI: {
            // FCVTZS Xd, Sn
            put_u32(b, 0x9E380000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        }
        case NCG_OP_MOVD_XR:
            // FMOV Sd, Xn  (lower 32 bits) — use FMOV Dd, Xn for 64
            put_u32(b, 0x9E670000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_MOVD_RX:
            put_u32(b, 0x9E660000u | ((uint32_t)xs << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_ADDSS:
            put_u32(b, 0x1E202800u | ((uint32_t)xs << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_SUBSS:
            put_u32(b, 0x1E203800u | ((uint32_t)xs << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_MULSS:
            put_u32(b, 0x1E200800u | ((uint32_t)xs << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_DIVSS:
            put_u32(b, 0x1E201800u | ((uint32_t)xs << 16) | ((uint32_t)xd << 5) | (uint32_t)xd);
            return 0;
        case NCG_OP_UCOMISS:
            // FCMP Sn, Sm
            put_u32(b, 0x1E202000u | ((uint32_t)xs << 16) | ((uint32_t)xd << 5));
            return 0;
        default:
            return -1;
    }
}
