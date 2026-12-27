//instructions.c
//aArch64 base encodings (sf=1, 64-bit) for docs and tests.
#include <stdint.h>

const uint32_t NCG_A64_ADD_RR   = 0x8B000000u;
const uint32_t NCG_A64_SUB_RR   = 0xCB000000u;
const uint32_t NCG_A64_ADD_IMM  = 0x91000000u;
const uint32_t NCG_A64_SUB_IMM  = 0xD1000000u;
const uint32_t NCG_A64_AND_RR   = 0x8A000000u;
const uint32_t NCG_A64_ORR_RR   = 0xAA000000u;
const uint32_t NCG_A64_EOR_RR   = 0xCA000000u;
const uint32_t NCG_A64_MUL      = 0x9B007C00u;
const uint32_t NCG_A64_SDIV     = 0x9AC00C00u;
const uint32_t NCG_A64_CMP_RR   = 0xEB00001Fu; 
const uint32_t NCG_A64_MOVZ     = 0xD2800000u;
const uint32_t NCG_A64_MOVK     = 0xF2800000u;
const uint32_t NCG_A64_LDR_IMM  = 0xF9400000u;
const uint32_t NCG_A64_STR_IMM  = 0xF9000000u;
const uint32_t NCG_A64_LDP      = 0xA9400000u;
const uint32_t NCG_A64_STP      = 0xA9000000u;
const uint32_t NCG_A64_B        = 0x14000000u;
const uint32_t NCG_A64_BL       = 0x94000000u;
const uint32_t NCG_A64_BR       = 0xD61F0000u;
const uint32_t NCG_A64_BLR      = 0xD63F0000u;
const uint32_t NCG_A64_RET      = 0xD65F03C0u;
const uint32_t NCG_A64_BCOND    = 0x54000000u;
const uint32_t NCG_A64_CBZ      = 0xB4000000u;
const uint32_t NCG_A64_CBNZ     = 0xB5000000u;
const uint32_t NCG_A64_SVC      = 0xD4000001u;
const uint32_t NCG_A64_NOP      = 0xD503201Fu;

//condition codes for B.cond
const uint32_t NCG_A64_EQ = 0x0;
const uint32_t NCG_A64_NE = 0x1;
const uint32_t NCG_A64_CS = 0x2;
const uint32_t NCG_A64_CC = 0x3;
const uint32_t NCG_A64_MI = 0x4;
const uint32_t NCG_A64_PL = 0x5;
const uint32_t NCG_A64_VS = 0x6;
const uint32_t NCG_A64_VC = 0x7;
const uint32_t NCG_A64_HI = 0x8;
const uint32_t NCG_A64_LS = 0x9;
const uint32_t NCG_A64_GE = 0xA;
const uint32_t NCG_A64_LT = 0xB;
const uint32_t NCG_A64_GT = 0xC;
const uint32_t NCG_A64_LE = 0xD;
const uint32_t NCG_A64_AL = 0xE;

int ncg_a64_is_branch_imm(uint32_t insn) {
    uint32_t top = insn & 0xFC000000u;
    return top == 0x14000000u || top == 0x94000000u ||
           (insn & 0xFF000010u) == 0x54000000u;
}
