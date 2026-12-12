//alignment.c
#include <stddef.h>
#include <stdint.h>

size_t ncg_align_up(size_t value, size_t align) {
    if (align == 0) return value;
    return (value + (align - 1)) & ~(align - 1);
}

size_t ncg_align_down(size_t value, size_t align) {
    if (align == 0) return value;
    return value & ~(align - 1);
}

int ncg_is_power_of_two(size_t n) {
    return n != 0 && (n & (n - 1)) == 0;
}

size_t ncg_type_align_for_size(size_t sz) {
    if (sz >= 8) return 8;
    if (sz >= 4) return 4;
    if (sz >= 2) return 2;
    return 1;
}
