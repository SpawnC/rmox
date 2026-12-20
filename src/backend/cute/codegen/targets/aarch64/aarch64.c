//aarch64.c
//
// Target glue / metadata for AArch64.
//
#include "../../../include/cute/target.h"

const NcgTarget *ncg_target_aarch64(void);

const char *ncg_a64_target_name(void) {
    return "aarch64";
}

int ncg_a64_is_available(void) {
    return 1;
}

int ncg_a64_elf_machine(void) {
    return 183; // EM_AARCH64
}

int ncg_a64_elf_class(void) {
    return 2; // ELFCLASS64
}

int ncg_a64_elf_data(void) {
    return 1; // ELFDATA2LSB
}

int ncg_a64_default_code_model(void) {
    // small
    return 0;
}

int ncg_a64_word_bits(void) {
    return 64;
}

const char *ncg_a64_triple(void) {
    return "aarch64-unknown-linux-gnu";
}

int ncg_a64_supports_red_zone(void) {
    return 0;
}
