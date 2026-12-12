//collect.c
#include "internal.h"

static int should_collect(void) {
    if (!g_heap.initialized || g_heap.collecting) return 0;
    size_t cap = g_heap.heap_capacity ? g_heap.heap_capacity : 1;
    double ratio = (double)g_heap.heap_used / (double)cap;
    double trigger = g_heap.cfg.trigger_ratio > 0.05 ? g_heap.cfg.trigger_ratio : 0.75;
    if (ratio >= trigger) return 1;
    if (g_heap.bytes_since_collect > (cap / 2)) return 1;
    if (g_heap.cfg.max_heap && g_heap.heap_used + 4096 >= g_heap.cfg.max_heap) return 1;
    return 0;
}

void gc_collect(void) {
    if (!g_heap.initialized) return;
    if (g_heap.collecting) return;
    g_heap.collecting = 1;
    uint64_t t0 = gc_now_ns();
    if (!gc_heap_validate()) {
        fprintf(stderr, "rmox-gc: warning: heap validation failed before collect\n");
    }
    gc_mark_run();
    uint64_t t1 = gc_now_ns();
    size_t freed = gc_sweep_run();
    uint64_t t2 = gc_now_ns();
    g_heap.stats.collections++;
    g_heap.stats.mark_time_ns += (t1 - t0);
    g_heap.stats.sweep_time_ns += (t2 - t1);
    g_heap.bytes_since_collect = 0;
    g_heap.collecting = 0;
    (void)freed;
}

void gc_collect_if_needed(void) {
    if (should_collect()) gc_collect();
}

void gc_get_stats(GcStats *out) {
    if (!out) return;
    *out = g_heap.stats;
    out->live_bytes = g_heap.heap_used;
    out->live_objects = (uint64_t)gc_debug_count_objects();
}

void gc_reset_stats(void) {
    memset(&g_heap.stats, 0, sizeof(g_heap.stats));
}
