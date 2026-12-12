//mark.c
#include "internal.h"

typedef struct MarkStack {
    GcBlock **items;
    int count;
    int cap;
} MarkStack;

static void ms_init(MarkStack *ms) {
    ms->cap = 512;
    ms->count = 0;
    ms->items = (GcBlock **)gc_xmalloc(sizeof(GcBlock *) * (size_t)ms->cap);
}

static void ms_free(MarkStack *ms) {
    gc_xfree(ms->items);
    ms->items = NULL;
    ms->count = ms->cap = 0;
}

static void ms_push(MarkStack *ms, GcBlock *b) {
    if (!b) return;
    if (b->header.flags & GC_FLAG_MARKED) return;
    b->header.flags |= GC_FLAG_MARKED;
    if (ms->count >= ms->cap) {
        int ncap = ms->cap * 2;
        if (ncap < 0) gc_panic("gc mark stack overflow");
        ms->items = (GcBlock **)gc_xrealloc(ms->items, sizeof(GcBlock *) * (size_t)ncap);
        ms->cap = ncap;
    }
    ms->items[ms->count++] = b;
}

static GcBlock *ms_pop(MarkStack *ms) {
    if (ms->count <= 0) return NULL;
    return ms->items[--ms->count];
}

static MarkStack *g_ms;

static int looks_like_block(GcBlock *b) {
    if (!b) return 0;
    if (!gc_pointer_in_heap(b)) return 0;
    if (b->header.size < GC_MIN_PAYLOAD || b->header.size > (16u * 1024u * 1024u)) return 0;
    return 1;
}

static void mark_visit_slot(void **slot, void *ud) {
    (void)ud;
    if (!slot || !*slot) return;
    void *p = *slot;
    if (!gc_pointer_in_heap(p)) return;
    GcBlock *b = gc_block_from_payload(p);
    if (!looks_like_block(b)) return;
    if ((void *)b->payload != p) {
        
        return;
    }
    ms_push(g_ms, b);
}

void gc_mark_object(GcBlock *b) {
    if (!b || !looks_like_block(b)) return;
    MarkStack local;
    int own = 0;
    if (!g_ms) {
        ms_init(&local);
        g_ms = &local;
        own = 1;
    }
    ms_push(g_ms, b);
    while (g_ms->count > 0) {
        GcBlock *cur = ms_pop(g_ms);
        if (!cur) break;
        gc_typeinfo_scan(cur, mark_visit_slot, NULL);
    }
    if (own) {
        ms_free(&local);
        g_ms = NULL;
    }
}

void gc_mark_roots(void) {
    MarkStack local;
    ms_init(&local);
    g_ms = &local;

    for (int i = 0; i < g_heap.root_count; i++) {
        void **slot = (void **)g_heap.roots[i];
        if (!slot) continue;
        mark_visit_slot(slot, NULL);
    }

    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all) {
        if (b->header.flags & GC_FLAG_PINNED)
            ms_push(g_ms, b);
    }

    
    gc_barrier_mark_dirty();

    while (g_ms->count > 0) {
        GcBlock *cur = ms_pop(g_ms);
        if (!cur) break;
        gc_typeinfo_scan(cur, mark_visit_slot, NULL);
    }

    ms_free(&local);
    g_ms = NULL;
    gc_barrier_clear_dirty();
}

void gc_mark_run(void) {
    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all)
        b->header.flags &= ~GC_FLAG_MARKED;
    gc_mark_roots();
}
