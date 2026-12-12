//sections.c
#include "../include/cute/object.h"
#include <string.h>

void ncg_section_init(NcgSection *s, NcgSecKind kind, size_t align) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->kind = kind;
    s->align = align ? align : 1;
    ncg_buf_init(&s->buf);
}

void ncg_section_free(NcgSection *s) {
    if (!s) return;
    ncg_buf_free(&s->buf);
    memset(s, 0, sizeof(*s));
}

size_t ncg_section_size(const NcgSection *s) {
    return s ? s->buf.len : 0;
}

int ncg_section_append(NcgSection *s, const void *data, size_t n) {
    if (!s) return -1;
    ncg_buf_bytes(&s->buf, data, n);
    return 0;
}

size_t ncg_section_align_pad(NcgSection *s, size_t align) {
    if (!s || align < 2) return 0;
    size_t cur = s->buf.len;
    size_t want = (cur + align - 1) & ~(align - 1);
    while (s->buf.len < want)
        ncg_buf_u8(&s->buf, 0);
    return want - cur;
}

const char *ncg_section_name(NcgSecKind k) {
    switch (k) {
        case NCG_SEC_TEXT: return ".text";
        case NCG_SEC_DATA: return ".data";
        case NCG_SEC_RODATA: return ".rodata";
        case NCG_SEC_BSS: return ".bss";
        default: return ".unknown";
    }
}
