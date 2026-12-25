//typeinfo.c
#include "internal.h"

void gc_typeinfo_init(void) {
    memset(g_heap.types, 0, sizeof(g_heap.types));
    
    g_heap.types[GC_TYPE_RAW].used = 1;
    g_heap.types[GC_TYPE_RAW].id = GC_TYPE_RAW;
    g_heap.types[GC_TYPE_STRING].used = 1;
    g_heap.types[GC_TYPE_STRING].id = GC_TYPE_STRING;
    g_heap.types[GC_TYPE_ARRAY].used = 1;
    g_heap.types[GC_TYPE_ARRAY].id = GC_TYPE_ARRAY;
    g_heap.types[GC_TYPE_STRUCT].used = 1;
    g_heap.types[GC_TYPE_STRUCT].id = GC_TYPE_STRUCT;
}

GcTypeInfo *gc_typeinfo_get(GcTypeId id) {
    if (id >= GC_MAX_TYPES) return NULL;
    if (!g_heap.types[id].used) return NULL;
    return &g_heap.types[id];
}

void gc_register_type(GcTypeId id, size_t size, const size_t *ptr_offsets, size_t n_offsets, GcFinalizer fin, void *fin_ud) {
    if (id >= GC_MAX_TYPES) gc_panic("gc_register_type: id %u out of range", id);
    if (n_offsets > GC_MAX_PTR_FIELDS) gc_panic("gc_register_type: too many pointer fields");
    GcTypeInfo *ti = &g_heap.types[id];
    ti->used = 1;
    ti->id = id;
    ti->size = size;
    ti->n_offsets = n_offsets;
    for (size_t i = 0; i < n_offsets; i++) ti->offsets[i] = ptr_offsets[i];
    ti->finalizer = fin;
    ti->finalizer_ud = fin_ud;
}

int gc_type_known(GcTypeId id) {
    return id < GC_MAX_TYPES && g_heap.types[id].used;
}

void gc_typeinfo_scan(GcBlock *b, void (*visit)(void **slot, void *ud), void *ud) {
    if (!b || !visit) return;
    if (b->header.flags & GC_FLAG_ATOMIC) return;
    GcTypeInfo *ti = gc_typeinfo_get(b->header.type_id);
    if (!ti) {
        
        size_t n = b->header.size / sizeof(void *);
        void **words = (void **)b->payload;
        for (size_t i = 0; i < n; i++) visit(&words[i], ud);
        return;
    }
    if (ti->n_offsets == 0) {
        if (b->header.type_id == GC_TYPE_RAW || b->header.type_id == GC_TYPE_ARRAY ||
            b->header.type_id == GC_TYPE_STRUCT) {
            size_t n = b->header.size / sizeof(void *);
            void **words = (void **)b->payload;
            for (size_t i = 0; i < n; i++) visit(&words[i], ud);
        }
        return;
    }
    for (size_t i = 0; i < ti->n_offsets; i++) {
        size_t off = ti->offsets[i];
        if (off + sizeof(void *) > b->header.size) continue;
        void **slot = (void **)((uint8_t *)b->payload + off);
        visit(slot, ud);
    }
}

void gc_register_ptr_pair_type(GcTypeId id, size_t struct_size, size_t off_a, size_t off_b) {
    size_t offs[2];
    size_t n = 0;
    if (off_a < struct_size) offs[n++] = off_a;
    if (off_b < struct_size) offs[n++] = off_b;
    gc_register_type(id, struct_size, offs, n, NULL, NULL);
}

void gc_register_ptr_array_type(GcTypeId id) {
    
    gc_register_type(id, 0, NULL, 0, NULL, NULL);
}

int gc_type_ptr_field_count(GcTypeId id) {
    GcTypeInfo *ti = gc_typeinfo_get(id);
    return ti ? (int)ti->n_offsets : 0;
}

size_t gc_type_ptr_field_offset(GcTypeId id, int index) {
    GcTypeInfo *ti = gc_typeinfo_get(id);
    if (!ti || index < 0 || (size_t)index >= ti->n_offsets) return (size_t)-1;
    return ti->offsets[index];
}


//
// Register a type with an arbitrary list of pointer field offsets.
//
void gc_register_offsets(GcTypeId id, size_t struct_size, const size_t *offs, size_t n) {
    gc_register_type(id, struct_size, offs, n, NULL, NULL);
}
