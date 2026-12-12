//elf.c
//shared ELF64 constants for reader and writer units

enum {
    NCG_ELF_ET_NONE = 0,
    NCG_ELF_ET_REL = 1,
    NCG_ELF_ET_EXEC = 2,
    NCG_ELF_ET_DYN = 3,
    NCG_ELF_EM_X86_64 = 62,
    NCG_ELF_SHT_NULL = 0,
    NCG_ELF_SHT_PROGBITS = 1,
    NCG_ELF_SHT_SYMTAB = 2,
    NCG_ELF_SHT_STRTAB = 3,
    NCG_ELF_SHT_RELA = 4,
    NCG_ELF_SHT_NOBITS = 8,
    NCG_ELF_SHF_WRITE = 1,
    NCG_ELF_SHF_ALLOC = 2,
    NCG_ELF_SHF_EXECINSTR = 4
};

int ncg_elf_is_rel(int type) {
    return type == NCG_ELF_ET_REL;
}

int ncg_elf_is_exec(int type) {
    return type == NCG_ELF_ET_EXEC;
}

int ncg_elf_machine_x64(int m) {
    return m == NCG_ELF_EM_X86_64;
}

int ncg_elf_class_64(const unsigned char *ident) {
    return ident && ident[0] == 0x7f && ident[1] == 'E' &&
           ident[2] == 'L' && ident[3] == 'F' && ident[4] == 2;
}
