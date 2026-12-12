//debug.c
#include "internal.h"

int gc_debug_count_objects(void) {
    int n = 0;
    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all) n++;
    return n;
}

int gc_debug_count_marked(void) {
    int n = 0;
    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all) {
        if (b->header.flags & GC_FLAG_MARKED) n++;
    }
    return n;
}

void gc_debug_dump(FILE *out) {
    if (!out) out = stderr;
    fprintf(out, "=== rmox-gc dump ===\n");
    fprintf(out, "initialized=%d collecting=%d gc_func_depth=%d\n",
            g_heap.initialized, g_heap.collecting, g_heap.gc_func_depth);
    fprintf(out, "heap_used=%zu heap_capacity=%zu roots=%d frames=%d\n",
            g_heap.heap_used, g_heap.heap_capacity, g_heap.root_count, g_heap.frame_depth);
    fprintf(out, "objects=%d\n", gc_debug_count_objects());
    int i = 0;
    for (GcBlock *b = g_heap.all_objects; b && i < 64; b = b->next_all, i++) {
        fprintf(out, "  obj[%d] payload=%p size=%zu type=%u flags=0x%x\n",
                i, (void *)b->payload, b->header.size, b->header.type_id, b->header.flags);
    }
    GcStats st;
    gc_get_stats(&st);
    fprintf(out, "stats: allocs=%llu collections=%llu freed_obj=%llu live_obj=%llu\n",
            (unsigned long long)st.allocations,
            (unsigned long long)st.collections,
            (unsigned long long)st.freed_objects,
            (unsigned long long)st.live_objects);
}

int gc_debug_is_payload(void *p) {
    if (!p || !gc_pointer_in_heap(p)) return 0;
    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all) {
        if ((void *)b->payload == p) return 1;
    }
    return 0;
}
