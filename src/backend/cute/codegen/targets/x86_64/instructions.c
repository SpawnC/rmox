//instructions.c
//named opcode bytes for documentation, tests, and external tools.
#include <stdint.h>

const uint8_t NCG_X64_MOV_RR     = 0x8B;
const uint8_t NCG_X64_MOV_RM     = 0x8B;
const uint8_t NCG_X64_MOV_MR     = 0x89;
const uint8_t NCG_X64_MOV_RI_RAX = 0xB8;
const uint8_t NCG_X64_ADD_RR     = 0x01;
const uint8_t NCG_X64_ADD_RI     = 0x81; // /0
const uint8_t NCG_X64_SUB_RR     = 0x29;
const uint8_t NCG_X64_SUB_RI     = 0x81; // /5
const uint8_t NCG_X64_CMP_RR     = 0x39;
const uint8_t NCG_X64_CMP_RI     = 0x81; // /7
const uint8_t NCG_X64_TEST_RR    = 0x85;
const uint8_t NCG_X64_AND_RR     = 0x21;
const uint8_t NCG_X64_OR_RR      = 0x09;
const uint8_t NCG_X64_XOR_RR     = 0x31;
const uint8_t NCG_X64_IMUL_RR    = 0xAF; // with 0F
const uint8_t NCG_X64_IDIV       = 0xF7; // /7
const uint8_t NCG_X64_NEG        = 0xF7; // /3
const uint8_t NCG_X64_NOT        = 0xF7; // /2
const uint8_t NCG_X64_PUSH       = 0x50;
const uint8_t NCG_X64_POP        = 0x58;
const uint8_t NCG_X64_RET        = 0xC3;
const uint8_t NCG_X64_CALL_REL   = 0xE8;
const uint8_t NCG_X64_CALL_R     = 0xFF; // /2
const uint8_t NCG_X64_JMP_REL    = 0xE9;
const uint8_t NCG_X64_JMP_R      = 0xFF; // /4
const uint8_t NCG_X64_JCC_NEAR   = 0x80; // after 0F
const uint8_t NCG_X64_LEA        = 0x8D;
const uint8_t NCG_X64_CQO        = 0x99; // with REX.W
const uint8_t NCG_X64_SHL_RI     = 0xC1; // /4
const uint8_t NCG_X64_SAR_RI     = 0xC1; // /7
const uint8_t NCG_X64_SYSCALL_0F = 0x05; // with 0F prefix
const uint8_t NCG_X64_NOP        = 0x90;
const uint8_t NCG_X64_INT3       = 0xCC;
const uint8_t NCG_X64_REX_W      = 0x48;

//jcc condition codes (low nibble of 0F 8x)
const uint8_t NCG_X64_CC_O  = 0x0;
const uint8_t NCG_X64_CC_NO = 0x1;
const uint8_t NCG_X64_CC_B  = 0x2;
const uint8_t NCG_X64_CC_AE = 0x3;
const uint8_t NCG_X64_CC_E  = 0x4;
const uint8_t NCG_X64_CC_NE = 0x5;
const uint8_t NCG_X64_CC_BE = 0x6;
const uint8_t NCG_X64_CC_A  = 0x7;
const uint8_t NCG_X64_CC_S  = 0x8;
const uint8_t NCG_X64_CC_NS = 0x9;
const uint8_t NCG_X64_CC_P  = 0xA;
const uint8_t NCG_X64_CC_NP = 0xB;
const uint8_t NCG_X64_CC_L  = 0xC;
const uint8_t NCG_X64_CC_GE = 0xD;
const uint8_t NCG_X64_CC_LE = 0xE;
const uint8_t NCG_X64_CC_G  = 0xF;

int ncg_x64_opcode_is_jcc(uint8_t op) {
    return op >= 0x80 && op <= 0x8F;
}

int ncg_x64_jcc_from_op(int ncg_op) {
    //map NcgOpcode-ish names via external callers; default E
    (void)ncg_op;
    return NCG_X64_CC_E;
}
