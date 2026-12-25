//api.c
#include "internal.h"

void gc_api_boot_defaults(void) {
    
}


void **gc_make_ptr_cell(void *initial) {
    void **cell = (void **)gc_alloc(sizeof(void *), GC_TYPE_STRUCT, 0);
    *cell = initial;
    return cell;
}

void *gc_load_ptr(void **cell) {
    return cell ? *cell : NULL;
}

void gc_store_ptr(void **cell, void *value) {
    if (!cell) return;
    *cell = value;
}

void *gc_calloc(size_t n, size_t sz, GcTypeId type_id) {
    if (sz != 0 && n > SIZE_MAX / sz) gc_panic("gc_calloc overflow");
    return gc_alloc(n * sz, type_id, 0);
}

void gc_force_collect(void) {
    gc_collect();
}

int gc_try_alloc(size_t size, GcTypeId type_id, void **out) {
    if (!out) return -1;
    if (!g_heap.initialized && gc_init(NULL) != 0) return -1;
    gc_collect_if_needed();
    GcBlock *b = gc_heap_alloc_block(size);
    if (!b) {
        gc_collect();
        b = gc_heap_alloc_block(size);
        if (!b) return -1;
    }
    b->header.type_id = type_id;
    b->header.flags = 0;
    gc_heap_link_object(b);
    g_heap.stats.allocations++;
    g_heap.stats.allocated_bytes += size;
    g_heap.stats.live_objects++;
    g_heap.stats.live_bytes += b->header.size;
    g_heap.bytes_since_collect += size + GC_HEADER_SIZE;
    *out = (void *)b->payload;
    return 0;
}

void gc_print_stats(void) {
    GcStats st;
    gc_get_stats(&st);
    fprintf(stderr,
            "rmox-gc: allocs=%llu bytes=%llu collects=%llu live_obj=%llu live_bytes=%llu freed=%llu\n",
            (unsigned long long)st.allocations,
            (unsigned long long)st.allocated_bytes,
            (unsigned long long)st.collections,
            (unsigned long long)st.live_objects,
            (unsigned long long)st.live_bytes,
            (unsigned long long)st.freed_objects);
}

//language builtin gc_used(): bytes held by objects not yet freed
long gc_used(void) {
    return (long)g_heap.heap_used;
}
