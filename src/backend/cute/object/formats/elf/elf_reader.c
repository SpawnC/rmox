//elf_reader.c
#include "../../../include/cute/object.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#pragma pack(push, 1)
typedef struct {
    uint8_t e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64_EhdrR;
#pragma pack(pop)

int ncg_elf_read_header(const char *path, int *out_type, int *out_machine, int *out_shnum) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    Elf64_EhdrR eh;
    if (fread(&eh, 1, sizeof(eh), f) != sizeof(eh)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    if (eh.e_ident[0] != 0x7f || eh.e_ident[1] != 'E' ||
        eh.e_ident[2] != 'L' || eh.e_ident[3] != 'F')
        return -1;
    if (out_type) *out_type = (int)eh.e_type;
    if (out_machine) *out_machine = (int)eh.e_machine;
    if (out_shnum) *out_shnum = (int)eh.e_shnum;
    return 0;
}

int ncg_elf_file_is_x64_rel(const char *path) {
    int ty = 0, mach = 0, sh = 0;
    if (ncg_elf_read_header(path, &ty, &mach, &sh) != 0) return 0;
    return ty == 1 && mach == 62;
}
