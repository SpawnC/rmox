//object.h
#ifndef NCG_OBJECT_H
#define NCG_OBJECT_H

#include <stddef.h>
#include <stdint.h>
#include "machine.h"

typedef enum {
    NCG_SEC_TEXT = 0,
    NCG_SEC_DATA,
    NCG_SEC_BSS,
    NCG_SEC_RODATA,
    NCG_SEC_COUNT
} NcgSecKind;

typedef struct NcgSection {
    NcgSecKind kind;
    NcgBuf buf;
    size_t align;
} NcgSection;

typedef enum {
    NCG_SYM_LOCAL = 0,
    NCG_SYM_GLOBAL,
    NCG_SYM_EXTERN
} NcgSymBind;

typedef struct NcgSymbol {
    char *name;
    NcgSymBind bind;
    NcgSecKind sec;
    size_t value;
    size_t size;
} NcgSymbol;

typedef struct NcgReloc {
    size_t offset;
    NcgSecKind sec;
    int sym_index;
    int type; 
    int64_t addend;
} NcgReloc;

typedef struct NcgObject {
    int e_machine; // 62=x86_64, 183=aarch64
    NcgSection sections[NCG_SEC_COUNT];
    NcgSymbol *symbols;
    int symbol_count;
    int symbol_cap;
    NcgReloc *relocs;
    int reloc_count;
    int reloc_cap;
} NcgObject;

void ncg_object_init(NcgObject *obj);
void ncg_object_free(NcgObject *obj);
int  ncg_object_add_symbol(NcgObject *obj, const char *name, NcgSymBind bind, NcgSecKind sec, size_t value, size_t size);
int  ncg_object_add_reloc(NcgObject *obj, size_t offset, NcgSecKind sec, int sym_index, int type, int64_t addend);
int  ncg_object_write_elf(const NcgObject *obj, const char *path);

#endif
