//elf_writer.c

//
// Role: write NcgObject as ELF64 relocatable (.o).
// Sections: .text .data .rodata .bss .rela.text .note.GNU-stack
//
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char *ncg_ncg_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (!p) return NULL;
    memcpy(p, s, n);
    return p;
}

#include <stdint.h>
#include "../../../include/cute/object.h"
#include "../../../include/cute/target.h"
#include "../../../include/cute/machine.h"

#pragma pack(push, 1)
typedef struct {
    uint8_t  e_ident[16];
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
} Elf64_Ehdr;

typedef struct {
    uint32_t sh_name;
    uint32_t sh_type;
    uint64_t sh_flags;
    uint64_t sh_addr;
    uint64_t sh_offset;
    uint64_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint64_t sh_addralign;
    uint64_t sh_entsize;
} Elf64_Shdr;

typedef struct {
    uint32_t st_name;
    uint8_t  st_info;
    uint8_t  st_other;
    uint16_t st_shndx;
    uint64_t st_value;
    uint64_t st_size;
} Elf64_Sym;

typedef struct {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t  r_addend;
} Elf64_Rela;
#pragma pack(pop)

#define SHT_NULL 0
#define SHT_PROGBITS 1
#define SHT_SYMTAB 2
#define SHT_STRTAB 3
#define SHT_RELA 4
#define SHT_NOBITS 8
#define SHF_WRITE 0x1
#define SHF_ALLOC 0x2
#define SHF_EXECINSTR 0x4
#define STB_LOCAL 0
#define STB_GLOBAL 1
#define STT_NOTYPE 0
#define STT_FUNC 2
#define STT_OBJECT 1
#define ELF64_ST_INFO(b,t) (((b)<<4)+((t)&0xf))
#define ELF64_R_INFO(s,t) (((uint64_t)(s)<<32)+(uint64_t)(t))

static uint32_t strtab_add(NcgBuf *st, const char *s) {
    uint32_t off = (uint32_t)st->len;
    ncg_buf_bytes(st, s, strlen(s) + 1);
    return off;
}

void ncg_object_init(NcgObject *obj) {
    if (!obj) return;
    memset(obj, 0, sizeof(*obj));
    {
        const NcgTarget *tg = ncg_target_current();
        obj->e_machine = (tg && tg->kind == NCG_TARGET_AARCH64) ? 183 : 62;
    }
    for (int i = 0; i < NCG_SEC_COUNT; i++) {
        ncg_buf_init(&obj->sections[i].buf);
        obj->sections[i].kind = (NcgSecKind)i;
        obj->sections[i].align = 1;
    }
    obj->sections[NCG_SEC_TEXT].align = 16;
    obj->sections[NCG_SEC_DATA].align = 8;
    obj->sections[NCG_SEC_RODATA].align = 8;
    obj->sections[NCG_SEC_BSS].align = 8;
}

void ncg_object_free(NcgObject *obj) {
    if (!obj) return;
    for (int i = 0; i < NCG_SEC_COUNT; i++)
        ncg_buf_free(&obj->sections[i].buf);
    free(obj->symbols);
    free(obj->relocs);
    memset(obj, 0, sizeof(*obj));
}

int ncg_object_add_symbol(NcgObject *obj, const char *name, NcgSymBind bind, NcgSecKind sec, size_t value, size_t size) {
    if (!obj || !name) return -1;
    //
    // If this name was introduced as EXTERN (forward call) and we now
    // define it as GLOBAL, upgrade the existing entry instead of
    // emitting both UND and GLOBAL for the same symbol.
    //
    for (int i = 0; i < obj->symbol_count; i++) {
        if (!obj->symbols[i].name || strcmp(obj->symbols[i].name, name) != 0)
            continue;
        if (obj->symbols[i].bind == NCG_SYM_EXTERN && bind == NCG_SYM_GLOBAL) {
            obj->symbols[i].bind = NCG_SYM_GLOBAL;
            obj->symbols[i].sec = sec;
            obj->symbols[i].value = value;
            obj->symbols[i].size = size;
            return i;
        }
        if (obj->symbols[i].bind == bind) {
            obj->symbols[i].sec = sec;
            obj->symbols[i].value = value;
            obj->symbols[i].size = size;
            return i;
        }
    }
    if (obj->symbol_count >= obj->symbol_cap) {
        int ncap = obj->symbol_cap ? obj->symbol_cap * 2 : 16;
        NcgSymbol *n = (NcgSymbol *)realloc(obj->symbols, sizeof(NcgSymbol) * (size_t)ncap);
        if (!n) return -1;
        obj->symbols = n;
        obj->symbol_cap = ncap;
    }
    int idx = obj->symbol_count++;
    obj->symbols[idx].name = ncg_strdup(name);
    obj->symbols[idx].bind = bind;
    obj->symbols[idx].sec = sec;
    obj->symbols[idx].value = value;
    obj->symbols[idx].size = size;
    return idx;
}

int ncg_object_add_reloc(NcgObject *obj, size_t offset, NcgSecKind sec, int sym_index, int type, int64_t addend) {
    if (!obj) return -1;
    if (obj->reloc_count >= obj->reloc_cap) {
        int ncap = obj->reloc_cap ? obj->reloc_cap * 2 : 16;
        NcgReloc *n = (NcgReloc *)realloc(obj->relocs, sizeof(NcgReloc) * (size_t)ncap);
        if (!n) return -1;
        obj->relocs = n;
        obj->reloc_cap = ncap;
    }
    int idx = obj->reloc_count++;
    obj->relocs[idx].offset = offset;
    obj->relocs[idx].sec = sec;
    obj->relocs[idx].sym_index = sym_index;
    obj->relocs[idx].type = type;
    obj->relocs[idx].addend = addend;
    return idx;
}

int ncg_object_write_elf(const NcgObject *obj, const char *path) {
    if (!obj || !path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    int nsym_user = obj->symbol_count;
    int *order = (int *)calloc((size_t)(nsym_user + 1), sizeof(int));
    int *remap = (int *)calloc((size_t)(nsym_user + 1), sizeof(int));
    int norder = 0;
    for (int i = 0; i < nsym_user; i++)
        if (obj->symbols[i].bind == NCG_SYM_LOCAL) order[norder++] = i;
    int first_global = norder + 1;
    for (int i = 0; i < nsym_user; i++)
        if (obj->symbols[i].bind != NCG_SYM_LOCAL) order[norder++] = i;
    for (int oi = 0; oi < norder; oi++)
        remap[order[oi]] = oi + 1;

    NcgBuf shstr;
    NcgBuf strtab;
    ncg_buf_init(&shstr);
    ncg_buf_init(&strtab);
    strtab_add(&shstr, "");
    uint32_t name_text = strtab_add(&shstr, ".text");
    uint32_t name_data = strtab_add(&shstr, ".data");
    uint32_t name_rodata = strtab_add(&shstr, ".rodata");
    uint32_t name_bss = strtab_add(&shstr, ".bss");
    uint32_t name_note = strtab_add(&shstr, ".note.GNU-stack");
    uint32_t name_symtab = strtab_add(&shstr, ".symtab");
    uint32_t name_strtab = strtab_add(&shstr, ".strtab");
    uint32_t name_shstrtab = strtab_add(&shstr, ".shstrtab");
    uint32_t name_rela = strtab_add(&shstr, ".rela.text");

    strtab_add(&strtab, "");
    uint32_t *name_offs = (uint32_t *)calloc((size_t)nsym_user + 1, sizeof(uint32_t));
    for (int oi = 0; oi < norder; oi++) {
        int i = order[oi];
        name_offs[i] = strtab_add(&strtab, obj->symbols[i].name ? obj->symbols[i].name : "");
    }

    enum { SH_NULL=0, SH_TEXT, SH_DATA, SH_RODATA, SH_BSS, SH_RELA, SH_SYMTAB, SH_STRTAB, SH_SHSTR, SH_NOTE, SH_COUNT };

    Elf64_Ehdr eh;
    memset(&eh, 0, sizeof(eh));
    eh.e_ident[0]=0x7f; eh.e_ident[1]='E'; eh.e_ident[2]='L'; eh.e_ident[3]='F';
    eh.e_ident[4]=2; eh.e_ident[5]=1; eh.e_ident[6]=1;
    eh.e_type = 1;
    eh.e_machine = (uint16_t)(obj->e_machine ? obj->e_machine : 62);
    eh.e_version = 1;
    eh.e_ehsize = sizeof(Elf64_Ehdr);
    eh.e_shentsize = sizeof(Elf64_Shdr);
    eh.e_shnum = SH_COUNT;
    eh.e_shstrndx = SH_SHSTR;

    size_t off = sizeof(Elf64_Ehdr);
    size_t off_text = off; off += obj->sections[NCG_SEC_TEXT].buf.len;
    size_t off_data = off; off += obj->sections[NCG_SEC_DATA].buf.len;
    size_t off_rodata = off; off += obj->sections[NCG_SEC_RODATA].buf.len;
    size_t off_bss = 0;
    size_t rela_sz = (size_t)obj->reloc_count * sizeof(Elf64_Rela);
    size_t off_rela = off; off += rela_sz;
    size_t nsym = (size_t)norder + 1;
    size_t sym_sz = nsym * sizeof(Elf64_Sym);
    size_t off_sym = off; off += sym_sz;
    size_t off_str = off; off += strtab.len;
    size_t off_shstr = off; off += shstr.len;
    eh.e_shoff = off;

    fwrite(&eh, 1, sizeof(eh), f);
    if (obj->sections[NCG_SEC_TEXT].buf.len)
        fwrite(obj->sections[NCG_SEC_TEXT].buf.data, 1, obj->sections[NCG_SEC_TEXT].buf.len, f);
    if (obj->sections[NCG_SEC_DATA].buf.len)
        fwrite(obj->sections[NCG_SEC_DATA].buf.data, 1, obj->sections[NCG_SEC_DATA].buf.len, f);
    if (obj->sections[NCG_SEC_RODATA].buf.len)
        fwrite(obj->sections[NCG_SEC_RODATA].buf.data, 1, obj->sections[NCG_SEC_RODATA].buf.len, f);

    for (int i = 0; i < obj->reloc_count; i++) {
        Elf64_Rela r;
        memset(&r, 0, sizeof(r));
        r.r_offset = obj->relocs[i].offset;
        int old_si = obj->relocs[i].sym_index;
        int new_si = (old_si >= 0 && old_si < nsym_user) ? remap[old_si] : 0;
        r.r_info = ELF64_R_INFO((uint64_t)new_si, (uint32_t)obj->relocs[i].type);
        r.r_addend = obj->relocs[i].addend;
        fwrite(&r, 1, sizeof(r), f);
    }

    Elf64_Sym zs; memset(&zs, 0, sizeof(zs));
    fwrite(&zs, 1, sizeof(zs), f);
    for (int oi = 0; oi < norder; oi++) {
        int i = order[oi];
        Elf64_Sym s; memset(&s, 0, sizeof(s));
        s.st_name = name_offs[i];
        int bind = obj->symbols[i].bind == NCG_SYM_LOCAL ? STB_LOCAL : STB_GLOBAL;
        int type = STT_FUNC;
        if (obj->symbols[i].sec == NCG_SEC_RODATA || obj->symbols[i].sec == NCG_SEC_DATA)
            type = STT_OBJECT;
        s.st_info = (uint8_t)ELF64_ST_INFO(bind, type);
        s.st_value = obj->symbols[i].value;
        s.st_size = obj->symbols[i].size;
        if (obj->symbols[i].bind == NCG_SYM_EXTERN) {
            s.st_shndx = 0;
        } else {
            switch (obj->symbols[i].sec) {
                case NCG_SEC_TEXT: s.st_shndx = SH_TEXT; break;
                case NCG_SEC_DATA: s.st_shndx = SH_DATA; break;
                case NCG_SEC_RODATA: s.st_shndx = SH_RODATA; break;
                case NCG_SEC_BSS: s.st_shndx = SH_BSS; break;
                default: s.st_shndx = SH_TEXT; break;
            }
        }
        fwrite(&s, 1, sizeof(s), f);
    }

    fwrite(strtab.data, 1, strtab.len, f);
    fwrite(shstr.data, 1, shstr.len, f);

    Elf64_Shdr sh[SH_COUNT];
    memset(sh, 0, sizeof(sh));
    sh[SH_TEXT].sh_name = name_text;
    sh[SH_TEXT].sh_type = SHT_PROGBITS;
    sh[SH_TEXT].sh_flags = SHF_ALLOC | SHF_EXECINSTR;
    sh[SH_TEXT].sh_offset = off_text;
    sh[SH_TEXT].sh_size = obj->sections[NCG_SEC_TEXT].buf.len;
    sh[SH_TEXT].sh_addralign = 16;

    sh[SH_DATA].sh_name = name_data;
    sh[SH_DATA].sh_type = SHT_PROGBITS;
    sh[SH_DATA].sh_flags = SHF_ALLOC | SHF_WRITE;
    sh[SH_DATA].sh_offset = off_data;
    sh[SH_DATA].sh_size = obj->sections[NCG_SEC_DATA].buf.len;
    sh[SH_DATA].sh_addralign = 8;

    sh[SH_RODATA].sh_name = name_rodata;
    sh[SH_RODATA].sh_type = SHT_PROGBITS;
    sh[SH_RODATA].sh_flags = SHF_ALLOC;
    sh[SH_RODATA].sh_offset = off_rodata;
    sh[SH_RODATA].sh_size = obj->sections[NCG_SEC_RODATA].buf.len;
    sh[SH_RODATA].sh_addralign = 8;

    sh[SH_BSS].sh_name = name_bss;
    sh[SH_BSS].sh_type = SHT_NOBITS;
    sh[SH_BSS].sh_flags = SHF_ALLOC | SHF_WRITE;
    sh[SH_BSS].sh_offset = off_bss;
    sh[SH_BSS].sh_size = obj->sections[NCG_SEC_BSS].buf.len;
    sh[SH_BSS].sh_addralign = 8;

    sh[SH_RELA].sh_name = name_rela;
    sh[SH_RELA].sh_type = SHT_RELA;
    sh[SH_RELA].sh_offset = off_rela;
    sh[SH_RELA].sh_size = rela_sz;
    sh[SH_RELA].sh_link = SH_SYMTAB;
    sh[SH_RELA].sh_info = SH_TEXT;
    sh[SH_RELA].sh_entsize = sizeof(Elf64_Rela);
    sh[SH_RELA].sh_addralign = 8;

    sh[SH_SYMTAB].sh_name = name_symtab;
    sh[SH_SYMTAB].sh_type = SHT_SYMTAB;
    sh[SH_SYMTAB].sh_offset = off_sym;
    sh[SH_SYMTAB].sh_size = sym_sz;
    sh[SH_SYMTAB].sh_link = SH_STRTAB;
    sh[SH_SYMTAB].sh_info = (uint32_t)first_global;
    sh[SH_SYMTAB].sh_entsize = sizeof(Elf64_Sym);
    sh[SH_SYMTAB].sh_addralign = 8;

    sh[SH_STRTAB].sh_name = name_strtab;
    sh[SH_STRTAB].sh_type = SHT_STRTAB;
    sh[SH_STRTAB].sh_offset = off_str;
    sh[SH_STRTAB].sh_size = strtab.len;
    sh[SH_STRTAB].sh_addralign = 1;

    sh[SH_SHSTR].sh_name = name_shstrtab;
    sh[SH_SHSTR].sh_type = SHT_STRTAB;
    sh[SH_SHSTR].sh_offset = off_shstr;
    sh[SH_SHSTR].sh_size = shstr.len;
    sh[SH_SHSTR].sh_addralign = 1;

    //
    // Empty .note.GNU-stack marks the object as not requiring an
    // executable stack (linker warning otherwise).
    //
    sh[SH_NOTE].sh_name = name_note;
    sh[SH_NOTE].sh_type = SHT_PROGBITS;
    sh[SH_NOTE].sh_flags = 0;
    sh[SH_NOTE].sh_offset = 0;
    sh[SH_NOTE].sh_size = 0;
    sh[SH_NOTE].sh_addralign = 1;

    fwrite(sh, 1, sizeof(sh), f);
    fclose(f);
    free(order);
    free(remap);
    free(name_offs);
    ncg_buf_free(&shstr);
    ncg_buf_free(&strtab);
    return 0;
}
