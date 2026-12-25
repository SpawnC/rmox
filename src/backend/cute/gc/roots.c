//roots.c
#include "internal.h"

void gc_roots_init(void) {
    g_heap.root_count = 0;
    g_heap.frame_depth = 0;
}

void gc_roots_shutdown(void) {
    g_heap.root_count = 0;
    g_heap.frame_depth = 0;
}

static void ensure_root_cap(int need) {
    if (need <= g_heap.root_cap) return;
    int ncap = g_heap.root_cap ? g_heap.root_cap : 1024;
    while (ncap < need) {
        if (ncap > GC_MAX_ROOTS / 2) {
            ncap = GC_MAX_ROOTS;
            break;
        }
        ncap *= 2;
    }
    if (need > GC_MAX_ROOTS) gc_panic("gc: too many roots");
    g_heap.roots = (void **)gc_xrealloc(g_heap.roots, sizeof(void *) * (size_t)ncap);
    g_heap.root_cap = ncap;
}

void gc_register_root(void **slot) {
    if (!slot) return;
    if (!g_heap.initialized) gc_init(NULL);
    for (int i = 0; i < g_heap.root_count; i++) {
        if (g_heap.roots[i] == (void *)slot) return;
    }
    ensure_root_cap(g_heap.root_count + 1);
    g_heap.roots[g_heap.root_count++] = (void *)slot;
}

void gc_unregister_root(void **slot) {
    if (!slot) return;
    for (int i = 0; i < g_heap.root_count; i++) {
        if (g_heap.roots[i] == (void *)slot) {
            g_heap.roots[i] = g_heap.roots[g_heap.root_count - 1];
            g_heap.root_count--;
            return;
        }
    }
}

void gc_push_frame(void) {
    if (!g_heap.initialized) gc_init(NULL);
    if (g_heap.frame_depth >= GC_MAX_FRAME_DEPTH) {
        g_heap.frame_depth++; //deep recursion: count only, roots come from the stack scan
        return;
    }
    g_heap.frame_root_base[g_heap.frame_depth] = g_heap.root_count;
    g_heap.frames[g_heap.frame_depth].start = g_heap.root_count;
    g_heap.frames[g_heap.frame_depth].count = 0;
    g_heap.frame_depth++;
}

void gc_pop_frame(void) {
    if (g_heap.frame_depth <= 0) return;
    g_heap.frame_depth--;
    if (g_heap.frame_depth >= GC_MAX_FRAME_DEPTH) return;
    int base = g_heap.frame_root_base[g_heap.frame_depth];
    if (base < 0) base = 0;
    if (base <= g_heap.root_count) g_heap.root_count = base;
}

void gc_frame_root(void **slot) {
    if (!slot) return;
    if (g_heap.frame_depth <= 0) {
        gc_register_root(slot);
        return;
    }
    gc_register_root(slot);
    if (g_heap.frame_depth <= GC_MAX_FRAME_DEPTH)
        g_heap.frames[g_heap.frame_depth - 1].count++;
}

int gc_root_count(void) {
    return g_heap.root_count;
}

int gc_frame_depth(void) {
    return g_heap.frame_depth;
}

void gc_clear_roots(void) {
    g_heap.root_count = 0;
    g_heap.frame_depth = 0;
}

void **gc_root_at(int index) {
    if (index < 0 || index >= g_heap.root_count) return NULL;
    return (void **)g_heap.roots[index];
}


static void *g_stack_lo;
static void *g_stack_hi;

void gc_set_stack_bounds(void *lo, void *hi) {
    if ((uintptr_t)lo > (uintptr_t)hi) {
        void *t = lo; lo = hi; hi = t;
    }
    g_stack_lo = lo;
    g_stack_hi = hi;
}

void gc_clear_stack_bounds(void) {
    g_stack_lo = NULL;
    g_stack_hi = NULL;
}

void *gc_stack_lo(void) { return g_stack_lo; }
void *gc_stack_hi(void) { return g_stack_hi; }
