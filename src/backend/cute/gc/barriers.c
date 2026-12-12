//barriers.c
#include "internal.h"



#define GC_DIRTY_MAX 8192

static void **dirty_slots[GC_DIRTY_MAX];
static int dirty_count;

void gc_barrier_write(void **slot, void *value) {
    if (!slot) return;
    *slot = value;
    if (!g_heap.initialized || g_heap.collecting) return;
    if (dirty_count < GC_DIRTY_MAX) {
        for (int i = 0; i < dirty_count; i++) {
            if (dirty_slots[i] == slot) return;
        }
        dirty_slots[dirty_count++] = slot;
    }
}

void *gc_barrier_read(void **slot) {
    return slot ? *slot : NULL;
}

void gc_barrier_clear_dirty(void) {
    dirty_count = 0;
}

void gc_barrier_mark_dirty(void) {
    for (int i = 0; i < dirty_count; i++) {
        void **slot = dirty_slots[i];
        if (!slot || !*slot) continue;
        if (!gc_pointer_in_heap(*slot)) continue;
        GcBlock *b = gc_block_from_payload(*slot);
        if (b) b->header.flags |= GC_FLAG_MARKED;
    }
}

int gc_barrier_dirty_count(void) {
    return dirty_count;
}
