//alloc.c
// expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include "internal.h"

static void *payload_of(GcBlock *b) {
    return b ? (void *)b->payload : NULL;
}

void *gc_object_from_payload(void *payload) {
    GcBlock *b = gc_block_from_payload(payload);
    return b ? (void *)&b->header : NULL;
}

void *gc_payload_from_object(GcObject *obj) {
    if (!obj) return NULL;
    GcBlock *b = (GcBlock *)obj;
    return (void *)b->payload;
}

void *gc_alloc(size_t size, GcTypeId type_id, GcFlags flags) {
    if (!g_heap.initialized) {
        if (gc_init(NULL) != 0) gc_panic("gc_alloc: gc_init failed");
    }
    if (!gc_in_gc_func() && g_heap.cfg.strict_gc_funcs) {
        
    }
    gc_collect_if_needed();
    GcBlock *b = gc_heap_alloc_block(size);
    if (!b) {
        gc_collect();
        b = gc_heap_alloc_block(size);
        if (!b) gc_panic("gc_alloc: out of GC heap (%zu)", size);
    }
    b->header.type_id = type_id;
    b->header.flags = flags & ~GC_FLAG_MARKED;
    if (size) memset(b->payload, 0, size);
    gc_heap_link_object(b);
    g_heap.stats.allocations++;
    g_heap.stats.allocated_bytes += size;
    g_heap.bytes_since_collect += size + GC_HEADER_SIZE;
    g_heap.stats.live_objects++;
    g_heap.stats.live_bytes += size + GC_HEADER_SIZE;
    if (g_heap.stats.live_bytes > g_heap.stats.peak_live_bytes)
        g_heap.stats.peak_live_bytes = g_heap.stats.live_bytes;
    return payload_of(b);
}

void *gc_alloc_array(size_t elem_size, size_t count, GcTypeId type_id) {
    if (elem_size != 0 && count > (SIZE_MAX / elem_size))
        gc_panic("gc_alloc_array: size overflow");
    size_t n = elem_size * count;
    void *p = gc_alloc(n, type_id ? type_id : GC_TYPE_ARRAY, GC_FLAG_ARRAY);
    return p;
}

void *gc_realloc_gc(void *ptr, size_t new_size) {
    if (!ptr) return gc_alloc(new_size, GC_TYPE_RAW, 0);
    if (!gc_pointer_in_heap(ptr))
        gc_panic("gc_realloc_gc: pointer is not a GC object");
    GcBlock *oldb = gc_block_from_payload(ptr);
    if (new_size <= oldb->header.size) {
        //
        // Do not shrink the stored capacity; only the logical use shrinks.
        // heap_used stays the same for the capacity still reserved.
        //
        (void)new_size;
        return ptr;
    }
    void *np = gc_alloc(new_size, oldb->header.type_id, oldb->header.flags & ~GC_FLAG_MARKED);
    memcpy(np, ptr, oldb->header.size);
    
    return np;
}

char *gc_strdup(const char *s) {
    if (!s) s = "";
    size_t n = strlen(s);
    char *p = (char *)gc_alloc(n + 1, GC_TYPE_STRING, GC_FLAG_ATOMIC);
    memcpy(p, s, n + 1);
    return p;
}

void gc_pin(void *payload) {
    GcBlock *b = gc_block_from_payload(payload);
    if (!b || !gc_pointer_in_heap(payload)) return;
    b->header.flags |= GC_FLAG_PINNED;
}

void gc_unpin(void *payload) {
    GcBlock *b = gc_block_from_payload(payload);
    if (!b || !gc_pointer_in_heap(payload)) return;
    b->header.flags &= ~GC_FLAG_PINNED;
}
