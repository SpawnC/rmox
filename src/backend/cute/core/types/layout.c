//layout.c
#include <stddef.h>
#include <stdint.h>
#include <string.h>

size_t ncg_align_up(size_t value, size_t align);

typedef struct NcgFieldLayout {
    const char *name;
    size_t size;
    size_t align;
    size_t offset;
} NcgFieldLayout;

size_t ncg_layout_struct(NcgFieldLayout *fields, int nfields, size_t *out_size, size_t *out_align) {
    size_t off = 0;
    size_t max_align = 1;
    for (int i = 0; i < nfields; i++) {
        size_t a = fields[i].align ? fields[i].align : 1;
        if (a > max_align) max_align = a;
        off = ncg_align_up(off, a);
        fields[i].offset = off;
        off += fields[i].size;
    }
    off = ncg_align_up(off, max_align);
    if (out_size) *out_size = off;
    if (out_align) *out_align = max_align;
    return off;
}

size_t ncg_layout_array(size_t elem_size, size_t elem_align, size_t count) {
    size_t stride = ncg_align_up(elem_size, elem_align ? elem_align : 1);
    return stride * count;
}
