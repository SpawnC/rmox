//relocations.c
#include "../include/cute/object.h"

enum {
    NCG_R_X86_64_64 = 1,
    NCG_R_X86_64_PC32 = 2,
    NCG_R_X86_64_PLT32 = 4,
    NCG_R_X86_64_32 = 10
};

int ncg_reloc_add_pc32(NcgObject *obj, size_t offset, NcgSecKind sec, int sym, int64_t addend) {
    return ncg_object_add_reloc(obj, offset, sec, sym, NCG_R_X86_64_PC32, addend);
}

int ncg_reloc_add_plt32(NcgObject *obj, size_t offset, NcgSecKind sec, int sym, int64_t addend) {
    return ncg_object_add_reloc(obj, offset, sec, sym, NCG_R_X86_64_PLT32, addend);
}

int ncg_reloc_add_abs64(NcgObject *obj, size_t offset, NcgSecKind sec, int sym, int64_t addend) {
    return ncg_object_add_reloc(obj, offset, sec, sym, NCG_R_X86_64_64, addend);
}

const char *ncg_reloc_type_name(int type) {
    switch (type) {
        case 1: return "R_X86_64_64";
        case 2: return "R_X86_64_PC32";
        case 4: return "R_X86_64_PLT32";
        case 10: return "R_X86_64_32";
        default: return "R_UNKNOWN";
    }
}
