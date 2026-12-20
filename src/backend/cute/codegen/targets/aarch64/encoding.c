//encoding.c
//
// AArch64 bit-field helpers used by encode.c
//
#include "../../../include/cute/machine.h"
#include <stdint.h>

uint32_t ncg_a64_pack_rd_rn_rm(uint32_t base, int rd, int rn, int rm) {
    return base | ((uint32_t)rm << 16) | ((uint32_t)rn << 5) | (uint32_t)rd;
}

uint32_t ncg_a64_pack_rd_rn_imm12(uint32_t base, int rd, int rn, uint32_t imm12) {
    return base | ((imm12 & 0xfffu) << 10) | ((uint32_t)rn << 5) | (uint32_t)rd;
}

uint32_t ncg_a64_pack_b_imm26(uint32_t base, int64_t imm26) {
    return base | ((uint32_t)imm26 & 0x03FFFFFFu);
}

uint32_t ncg_a64_pack_bcond(uint32_t base, int cond, int64_t imm19) {
    return (base & 0xFF00001Fu) |
           (((uint32_t)imm19 & 0x7FFFFu) << 5) |
           (uint32_t)(cond & 15);
}

uint32_t ncg_a64_pack_movz(int rd, uint16_t imm, int hw) {
    return 0xD2800000u | ((uint32_t)(hw & 3) << 21) |
           ((uint32_t)imm << 5) | (uint32_t)rd;
}

uint32_t ncg_a64_pack_movk(int rd, uint16_t imm, int hw) {
    return 0xF2800000u | ((uint32_t)(hw & 3) << 21) |
           ((uint32_t)imm << 5) | (uint32_t)rd;
}

uint32_t ncg_a64_pack_ldr_uoff(int rt, int rn, uint32_t imm12) {
    // LDR Xt, [Xn, #imm12*8]
    return 0xF9400000u | ((imm12 & 0xfffu) << 10) |
           ((uint32_t)rn << 5) | (uint32_t)rt;
}

uint32_t ncg_a64_pack_str_uoff(int rt, int rn, uint32_t imm12) {
    return 0xF9000000u | ((imm12 & 0xfffu) << 10) |
           ((uint32_t)rn << 5) | (uint32_t)rt;
}

int ncg_a64_is_sp(int r) { return r == 31; }

void ncg_a64_put_u32(NcgBuf *b, uint32_t w) {
    ncg_buf_u8(b, (uint8_t)(w));
    ncg_buf_u8(b, (uint8_t)(w >> 8));
    ncg_buf_u8(b, (uint8_t)(w >> 16));
    ncg_buf_u8(b, (uint8_t)(w >> 24));
}

int ncg_a64_imm12_ok(uint32_t imm) {
    return imm <= 0xfffu;
}

int ncg_a64_imm26_ok(int64_t byte_off) {
    // B/BL: imm26 is instruction count (byte_off / 4), signed 26-bit
    int64_t imm = byte_off / 4;
    return imm >= -(1 << 25) && imm < (1 << 25);
}

int ncg_a64_imm19_ok(int64_t byte_off) {
    int64_t imm = byte_off / 4;
    return imm >= -(1 << 18) && imm < (1 << 18);
}
