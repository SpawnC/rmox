//encoding.c
#include "../../../include/cute/machine.h"
#include <stdint.h>

uint8_t ncg_x64_rex(int w, int r, int x, int b) {
    uint8_t rex = 0x40;
    if (w) rex |= 8;
    if (r) rex |= 4;
    if (x) rex |= 2;
    if (b) rex |= 1;
    return rex;
}

uint8_t ncg_x64_modrm(int mod, int reg, int rm) {
    return (uint8_t)(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7));
}

uint8_t ncg_x64_sib(int scale, int index, int base) {
    int sc = 0;
    if (scale == 2) sc = 1;
    else if (scale == 4) sc = 2;
    else if (scale == 8) sc = 3;
    return (uint8_t)((sc << 6) | ((index & 7) << 3) | (base & 7));
}

int ncg_x64_imm_is_i8(int64_t v) {
    return v >= -128 && v <= 127;
}

int ncg_x64_imm_is_i32(int64_t v) {
    return v >= -2147483648LL && v <= 2147483647LL;
}
