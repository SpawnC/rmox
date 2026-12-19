//instructions.c
//
// Named opcode constants for AArch64 fixed-width encoding.
//
#include <stdint.h>

const uint32_t NCG_A64_ADD_RR   = 0x8B000000u;
const uint32_t NCG_A64_SUB_RR   = 0xCB000000u;
const uint32_t NCG_A64_ADD_IMM  = 0x91000000u;
const uint32_t NCG_A64_SUB_IMM  = 0xD1000000u;
const uint32_t NCG_A64_ORR_RR   = 0xAA000000u;
const uint32_t NCG_A64_AND_RR   = 0x8A000000u;
const uint32_t NCG_A64_EOR_RR   = 0xCA000000u;
const uint32_t NCG_A64_MOVZ     = 0xD2800000u;
const uint32_t NCG_A64_MOVK     = 0xF2800000u;
const uint32_t NCG_A64_LDR_X    = 0xF9400000u;
const uint32_t NCG_A64_STR_X    = 0xF9000000u;
const uint32_t NCG_A64_B        = 0x14000000u;
const uint32_t NCG_A64_BL       = 0x94000000u;
const uint32_t NCG_A64_BR       = 0xD61F0000u;
const uint32_t NCG_A64_RET      = 0xD65F03C0u;
const uint32_t NCG_A64_SVC      = 0xD4000001u;
const uint32_t NCG_A64_BCOND    = 0x54000000u;
const uint32_t NCG_A64_MUL      = 0x9B007C00u;
const uint32_t NCG_A64_SDIV     = 0x9AC00C00u;
