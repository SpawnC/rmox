//policy.c
#include "internal.h"

int gc_scan_whole_stack = 0;

void gc_policy_init(void) {
    g_heap.gc_func_depth = 0;
}

void gc_enter_gc_func(void) {
    if (!g_heap.initialized) gc_init(NULL);
    gc_scan_whole_stack = 1; //compiled program: roots live anywhere on the stack
    g_heap.gc_func_depth++;
    gc_push_frame();
}

void gc_leave_gc_func(void) {
    if (g_heap.gc_func_depth > 0) {
        gc_pop_frame();
        g_heap.gc_func_depth--;
    }
    gc_collect_if_needed();
}

int gc_in_gc_func(void) {
    return g_heap.gc_func_depth > 0;
}

int gc_policy_allow_manual(const char *op) {
    (void)op;
    if (!g_heap.cfg.strict_gc_funcs) return 1;
    if (gc_in_gc_func()) return 0;
    return 1;
}

int gc_check_manual_memory(const char *op_name) {
    if (gc_policy_allow_manual(op_name)) return 0;
    fprintf(stderr,
        "rmox-gc: error: manual memory management ('%s') is not allowed inside a gc function\n"
        "         use gc-managed pointers only; raw_alloc/raw_free/raw_realloc are banned here\n",
        op_name ? op_name : "manual");
    return -1;
}
