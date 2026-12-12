//symbols.c
#include "../include/cute/object.h"
#include <string.h>
#include <stdlib.h>

char *ncg_strdup(const char *s);

int ncg_symbols_find(const NcgObject *obj, const char *name) {
    if (!obj || !name) return -1;
    for (int i = 0; i < obj->symbol_count; i++) {
        if (obj->symbols[i].name && strcmp(obj->symbols[i].name, name) == 0)
            return i;
    }
    return -1;
}

const NcgSymbol *ncg_symbols_get(const NcgObject *obj, int index) {
    if (!obj || index < 0 || index >= obj->symbol_count) return 0;
    return &obj->symbols[index];
}

int ncg_symbols_set_value(NcgObject *obj, int index, size_t value, size_t size) {
    if (!obj || index < 0 || index >= obj->symbol_count) return -1;
    obj->symbols[index].value = value;
    obj->symbols[index].size = size;
    return 0;
}

int ncg_symbols_is_global(const NcgObject *obj, int index) {
    if (!obj || index < 0 || index >= obj->symbol_count) return 0;
    return obj->symbols[index].bind == NCG_SYM_GLOBAL ||
           obj->symbols[index].bind == NCG_SYM_EXTERN;
}

int ncg_symbols_is_defined(const NcgObject *obj, int index) {
    if (!obj || index < 0 || index >= obj->symbol_count) return 0;
    return obj->symbols[index].bind != NCG_SYM_EXTERN;
}
