//gc_bundle.c
// Compile-once amalgamation of the mark-sweep GC for native links.
// Include path must cover src/backend/cute/gc.
#include "../gc/heap.c"
#include "../gc/alloc.c"
#include "../gc/roots.c"
#include "../gc/typeinfo.c"
#include "../gc/mark.c"
#include "../gc/sweep.c"
#include "../gc/collect.c"
#include "../gc/policy.c"
#include "../gc/api.c"
#include "../gc/barriers.c"
#include "../gc/debug.c"
