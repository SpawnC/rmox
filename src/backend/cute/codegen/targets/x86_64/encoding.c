//encoding.c
//
// Shared x86-64 bit packing helpers used by encode.c
//
#include "../../../include/cute/machine.h"
#include <stdint.h>

void ncg_x64_emit_rex(NcgBuf *b, int w, int r, int x, int rb) {
    uint8_t rex = 0x40;
    if (w) rex |= 8;
    if (r) rex |= 4;
    if (x) rex |= 2;
    if (rb) rex |= 1;
    if (rex != 0x40 || w || r || x || rb)
        ncg_buf_u8(b, rex);
}

void ncg_x64_emit_modrm(NcgBuf *b, int mod, int reg, int rm) {
    ncg_buf_u8(b, (uint8_t)(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7)));
}

void ncg_x64_emit_sib(NcgBuf *b, int scale, int index, int base) {
    ncg_buf_u8(b, (uint8_t)(((scale & 3) << 6) | ((index & 7) << 3) | (base & 7)));
}

void ncg_x64_emit_u8(NcgBuf *b, uint8_t v) { ncg_buf_u8(b, v); }

void ncg_x64_emit_u32(NcgBuf *b, uint32_t v) {
    ncg_buf_u8(b, (uint8_t)v);
    ncg_buf_u8(b, (uint8_t)(v >> 8));
    ncg_buf_u8(b, (uint8_t)(v >> 16));
    ncg_buf_u8(b, (uint8_t)(v >> 24));
}

void ncg_x64_emit_u64(NcgBuf *b, uint64_t v) {
    ncg_x64_emit_u32(b, (uint32_t)v);
    ncg_x64_emit_u32(b, (uint32_t)(v >> 32));
}

int ncg_x64_imm_is_i8(int64_t v) {
    return v >= -128 && v <= 127;
}

int ncg_x64_imm_is_i32(int64_t v) {
    return v >= (int64_t)(-2147483647 - 1) && v <= 2147483647;
}

// emit ModRM + optional SIB + disp for [base + disp]
// returns 0 on success
int ncg_x64_emit_mem(NcgBuf *b, int reg_field, int base_reg, int32_t disp) {
    int br = base_reg & 7;
    int ext_b = (base_reg >> 3) & 1;
    int ext_r = (reg_field >> 3) & 1;
    ncg_x64_emit_rex(b, 1, ext_r, 0, ext_b);
    if (disp == 0 && br != 5) {
        // mod=00, no disp (except rbp)
        ncg_x64_emit_modrm(b, 0, reg_field & 7, br);
        if (br == 4) ncg_x64_emit_sib(b, 0, 4, 4); // rsp needs SIB
        return 0;
    }
    if (ncg_x64_imm_is_i8(disp) && br != 4) {
        ncg_x64_emit_modrm(b, 1, reg_field & 7, br);
        ncg_buf_u8(b, (uint8_t)disp);
        return 0;
    }
    ncg_x64_emit_modrm(b, 2, reg_field & 7, br);
    if (br == 4) ncg_x64_emit_sib(b, 0, 4, 4);
    ncg_x64_emit_u32(b, (uint32_t)disp);
    return 0;
}

int ncg_x64_modrm_byte(int mod, int reg, int rm) {
    return ((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7);
}
