//selftest.c
#include "gc.h"
#include "internal.h"
#include <stdio.h>
#include <assert.h>

static int failed;

static void expect(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL: %s\n", msg);
        failed++;
    }
}

static void test_basic_alloc_collect(void) {
    gc_init(NULL);
    gc_enter_gc_func();
    void *root = NULL;
    gc_frame_root(&root);
    root = gc_alloc(32, GC_TYPE_RAW, 0);
    expect(root != NULL, "alloc");
    expect(gc_debug_count_objects() >= 1, "live objects");
    void *tmp = gc_alloc(64, GC_TYPE_RAW, 0);
    expect(tmp != NULL, "tmp alloc");
    (void)tmp;
    gc_collect();
    
    expect(gc_debug_is_payload(root), "root still live");
    gc_leave_gc_func();
    gc_shutdown();
}

static void test_manual_ban(void) {
    gc_init(NULL);
    gc_enter_gc_func();
    expect(gc_check_manual_memory("raw_free") != 0, "ban manual in gc func");
    gc_leave_gc_func();
    expect(gc_check_manual_memory("raw_free") == 0, "allow manual outside");
    gc_shutdown();
}

static void test_string_and_stats(void) {
    gc_init(NULL);
    gc_enter_gc_func();
    char *s = gc_strdup("hello");
    expect(s && s[0] == 'h', "strdup");
    void *a = gc_alloc_array(8, 10, GC_TYPE_ARRAY);
    expect(a != NULL, "array");
    gc_collect();
    GcStats st;
    gc_get_stats(&st);
    expect(st.allocations >= 2, "stats allocations");
    gc_leave_gc_func();
    gc_shutdown();
}

static void test_pin(void) {
    gc_init(NULL);
    gc_enter_gc_func();
    void *p = gc_alloc(16, GC_TYPE_RAW, 0);
    gc_pin(p);
    gc_collect();
    expect(gc_debug_is_payload(p), "pinned survives without root");
    gc_unpin(p);
    gc_collect();
    gc_leave_gc_func();
    gc_shutdown();
}

int gc_selftest_main(void) {
    failed = 0;
    test_basic_alloc_collect();
    test_manual_ban();
    test_string_and_stats();
    test_pin();
    if (failed) {
        fprintf(stderr, "gc selftest: %d failed\n", failed);
        return 1;
    }
    fprintf(stderr, "gc selftest: ok\n");
    return 0;
}

#ifdef GC_SELFTEST_MAIN
int main(void) { return gc_selftest_main(); }
#endif
