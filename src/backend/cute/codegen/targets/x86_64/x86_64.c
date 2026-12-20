//x86_64.c
//
// Target glue / metadata for x86_64.
//
#include "../../../include/cute/target.h"

const NcgTarget *ncg_target_x86_64(void);

const char *ncg_x64_target_name(void) {
    return "x86_64";
}

int ncg_x64_is_available(void) {
    return 1;
}

int ncg_x64_elf_machine(void) {
    return 62; // EM_X86_64
}

int ncg_x64_elf_class(void) {
    return 2; // ELFCLASS64
}

int ncg_x64_elf_data(void) {
    return 1; // ELFDATA2LSB
}

int ncg_x64_default_code_model(void) {
    // 0 = small, 1 = medium, 2 = large
    return 0;
}

int ncg_x64_supports_red_zone(void) {
    return 1;
}

int ncg_x64_word_bits(void) {
    return 64;
}

const char *ncg_x64_triple(void) {
    return "x86_64-unknown-linux-gnu";
}
