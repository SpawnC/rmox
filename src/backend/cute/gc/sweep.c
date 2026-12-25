//sweep.c
#include "internal.h"

void gc_heap_freelist_push(GcBlock *b);

size_t gc_sweep_run(void) {
    size_t freed = 0;
    size_t freed_bytes = 0;
    GcBlock *b = g_heap.all_objects;
    GcBlock *prev = NULL;
    while (b) {
        GcBlock *next = b->next_all;
        int keep = ((b->header.flags & GC_FLAG_MARKED) != 0) ||
                   ((b->header.flags & GC_FLAG_PINNED) != 0);
        if (!keep) {
            GcTypeInfo *ti = gc_typeinfo_get(b->header.type_id);
            if (ti && ti->finalizer)
                ti->finalizer(b->payload, ti->finalizer_ud);
            size_t bytes = b->header.size + GC_HEADER_SIZE;
            freed_bytes += bytes;
            freed++;
            if (prev) prev->next_all = next;
            else g_heap.all_objects = next;
            if (g_heap.heap_used >= bytes) g_heap.heap_used -= bytes;
            else g_heap.heap_used = 0;
            b->next_all = NULL;
            b->header.flags = 0;
            b->header.type_id = GC_TYPE_RAW;
            gc_heap_set_live(b, 0);
            b = next;
            continue;
        }
        b->header.flags &= ~GC_FLAG_MARKED;
        prev = b;
        b = next;
    }
    gc_heap_rebuild_free();
    g_heap.live_after_collect = g_heap.heap_used;
    g_heap.stats.freed_objects += freed;
    g_heap.stats.freed_bytes += freed_bytes;
    if (g_heap.stats.live_objects >= freed) g_heap.stats.live_objects -= freed;
    else g_heap.stats.live_objects = 0;
    if (g_heap.stats.live_bytes >= freed_bytes) g_heap.stats.live_bytes -= freed_bytes;
    else g_heap.stats.live_bytes = 0;
    return freed;
}
