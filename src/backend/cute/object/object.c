//object.c
#include "../include/cute/object.h"
#include <string.h>

int ncg_object_text_size(const NcgObject *obj) {
    return obj ? (int)obj->sections[NCG_SEC_TEXT].buf.len : 0;
}

int ncg_object_data_size(const NcgObject *obj) {
    return obj ? (int)obj->sections[NCG_SEC_DATA].buf.len : 0;
}

int ncg_object_rodata_size(const NcgObject *obj) {
    return obj ? (int)obj->sections[NCG_SEC_RODATA].buf.len : 0;
}

int ncg_object_symbol_count(const NcgObject *obj) {
    return obj ? obj->symbol_count : 0;
}

int ncg_object_reloc_count(const NcgObject *obj) {
    return obj ? obj->reloc_count : 0;
}

int ncg_object_has_symbol(const NcgObject *obj, const char *name) {
    if (!obj || !name) return 0;
    for (int i = 0; i < obj->symbol_count; i++) {
        if (obj->symbols[i].name && strcmp(obj->symbols[i].name, name) == 0)
            return 1;
    }
    return 0;
}
