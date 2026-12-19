//encoding.c
//
// Helpers shared by aarch64 encode paths (bitfield packing).
//
#include "../../../include/cute/machine.h"
#include <stdint.h>

uint32_t ncg_a64_pack_rd_rn_rm(uint32_t base, int rd, int rn, int rm) {
    return base | ((uint32_t)rm << 16) | ((uint32_t)rn << 5) | (uint32_t)rd;
}

uint32_t ncg_a64_pack_rd_rn_imm12(uint32_t base, int rd, int rn, uint32_t imm12) {
    return base | ((imm12 & 0xfffu) << 10) | ((uint32_t)rn << 5) | (uint32_t)rd;
}

int ncg_a64_is_sp(int r) { return r == 31; }
int ncg_a64_is_zr(int r) { return r == 31; }
