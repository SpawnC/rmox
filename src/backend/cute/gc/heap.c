//heap.c

//
// Role: GC heap segments, freelist, and block allocation.
//
#include "internal.h"

GcHeap g_heap;

enum { GC_N_BINS = 32 };

static size_t bin_size_table[GC_N_BINS];
static GcBlock *bin_free[GC_N_BINS];

static void bins_init(void) {
    size_t s = 16;
    for (int i = 0; i < GC_N_BINS; i++) {
        bin_size_table[i] = s;
        bin_free[i] = NULL;
        if (s < 256) s += 16;
        else if (s < 4096) s *= 2;
        else s += 4096;
    }
}

static int size_to_bin(size_t payload) {
    for (int i = 0; i < GC_N_BINS; i++) {
        if (payload <= bin_size_table[i]) return i;
    }
    return GC_N_BINS - 1;
}

void *gc_xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) gc_panic("gc: out of host memory (%zu)", n);
    return p;
}

void *gc_xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) gc_panic("gc: host realloc failed (%zu)", n);
    return q;
}

void gc_xfree(void *p) {
    free(p);
}

void gc_panic(const char *fmt, ...) {
    va_list ap;
    fprintf(stderr, "rmox-gc: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    abort();
}

uint64_t gc_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static GcSegment *segment_new(size_t capacity) {
    if (capacity < GC_SEGMENT_SIZE) capacity = GC_SEGMENT_SIZE;
    capacity = GC_ALIGN_UP(capacity);
    GcSegment *s = (GcSegment *)gc_xmalloc(sizeof(GcSegment));
    s->base = (uint8_t *)gc_xmalloc(capacity);
    s->capacity = capacity;
    s->used = 0;
    s->next = NULL;
    memset(s->base, 0, capacity);
    return s;
}

static void segment_free_all(GcSegment *s) {
    while (s) {
        GcSegment *n = s->next;
        gc_xfree(s->base);
        gc_xfree(s);
        s = n;
    }
}

int gc_heap_grow(size_t need) {
    size_t cap = GC_SEGMENT_SIZE;
    if (need + 256 > cap) cap = GC_ALIGN_UP(need + 256);
    if (g_heap.cfg.max_heap && g_heap.heap_capacity + cap > g_heap.cfg.max_heap) {
        if (g_heap.heap_capacity >= g_heap.cfg.max_heap) return 0;
        cap = g_heap.cfg.max_heap - g_heap.heap_capacity;
        if (cap < need) return 0;
    }
    GcSegment *s = segment_new(cap);
    s->next = g_heap.segments;
    g_heap.segments = s;
    g_heap.heap_capacity += s->capacity;
    return 1;
}

static void *segment_bump(size_t total) {
    total = GC_ALIGN_UP(total);
    for (GcSegment *s = g_heap.segments; s; s = s->next) {
        size_t aligned = GC_ALIGN_UP(s->used);
        size_t pad = aligned - s->used;
        if (s->used + pad + total <= s->capacity) {
            s->used += pad;
            void *p = s->base + s->used;
            s->used += total;
            return p;
        }
    }
    if (!gc_heap_grow(total)) return NULL;
    GcSegment *s = g_heap.segments;
    size_t aligned = GC_ALIGN_UP(s->used);
    size_t pad = aligned - s->used;
    s->used += pad;
    void *p = s->base + s->used;
    s->used += total;
    return p;
}

static void freelist_push(GcBlock *b) {
    int bin = size_to_bin(b->header.size);
    b->next_free = bin_free[bin];
    bin_free[bin] = b;
}

static GcBlock *freelist_pop(size_t payload) {
    int bin = size_to_bin(payload);
    for (int i = bin; i < GC_N_BINS; i++) {
        GcBlock *b = bin_free[i];
        GcBlock *prev = NULL;
        while (b) {
            if (b->header.size >= payload) {
                if (prev) prev->next_free = b->next_free;
                else bin_free[i] = b->next_free;
                b->next_free = NULL;
                return b;
            }
            prev = b;
            b = b->next_free;
        }
    }
    return NULL;
}

GcBlock *gc_heap_alloc_block(size_t payload) {
    if (payload < GC_MIN_PAYLOAD) payload = GC_MIN_PAYLOAD;
    payload = GC_ALIGN_UP(payload);
    size_t total = GC_ALIGN_UP(sizeof(GcBlock) + payload);

    GcBlock *reuse = freelist_pop(payload);
    if (reuse) {
        //
        // Keep the original capacity. Shrinking size permanently lost
        // the rest of the block on later free/reuse.
        //
        if (reuse->header.size < payload)
            reuse->header.size = payload;
        reuse->header.flags = 0;
        reuse->header.type_id = GC_TYPE_RAW;
        reuse->header.reserved = 0;
        memset(reuse->payload, 0, reuse->header.size);
        g_heap.heap_used += reuse->header.size + GC_HEADER_SIZE;
        return reuse;
    }

    void *mem = segment_bump(total);
    if (!mem) return NULL;
    GcBlock *b = (GcBlock *)mem;
    b->header.size = payload;
    b->header.flags = 0;
    b->header.type_id = GC_TYPE_RAW;
    b->header.reserved = 0;
    b->next_all = NULL;
    b->next_free = NULL;
    memset(b->payload, 0, payload);
    g_heap.heap_used += payload + GC_HEADER_SIZE;
    return b;
}

void gc_heap_link_object(GcBlock *b) {
    b->next_all = g_heap.all_objects;
    g_heap.all_objects = b;
}

void gc_heap_unlink_and_free(GcBlock *b) {
    GcBlock **pp = &g_heap.all_objects;
    while (*pp) {
        if (*pp == b) {
            *pp = b->next_all;
            break;
        }
        pp = &(*pp)->next_all;
    }
    if (g_heap.heap_used >= b->header.size + GC_HEADER_SIZE)
        g_heap.heap_used -= b->header.size + GC_HEADER_SIZE;
    else
        g_heap.heap_used = 0;
    b->header.flags = 0;
    freelist_push(b);
}

void gc_heap_freelist_push(GcBlock *b) {
    if (!b) return;
    b->next_all = NULL;
    freelist_push(b);
}

GcBlock *gc_block_from_payload(void *payload) {
    if (!payload) return NULL;
    return (GcBlock *)((uint8_t *)payload - offsetof(GcBlock, payload));
}

int gc_pointer_in_heap(const void *p) {
    if (!p) return 0;
    const uint8_t *u = (const uint8_t *)p;
    for (GcSegment *s = g_heap.segments; s; s = s->next) {
        if (u >= s->base && u < s->base + s->capacity) return 1;
    }
    return 0;
}

size_t gc_heap_used(void) {
    return g_heap.heap_used;
}

size_t gc_heap_capacity(void) {
    return g_heap.heap_capacity;
}

int gc_heap_validate(void) {
    size_t count = 0;
    size_t bytes = 0;
    for (GcBlock *b = g_heap.all_objects; b; b = b->next_all) {
        if (!gc_pointer_in_heap(b)) return 0;
        if (b->header.size < GC_MIN_PAYLOAD) return 0;
        count++;
        bytes += b->header.size + GC_HEADER_SIZE;
    }
    (void)count;
    (void)bytes;
    return 1;
}

void gc_default_config(GcConfig *cfg) {
    if (!cfg) return;
    cfg->initial_heap = 4u * 1024u * 1024u;
    cfg->max_heap = 256u * 1024u * 1024u;
    cfg->nursery_size = 1u * 1024u * 1024u;
    cfg->trigger_ratio = 0.75;
    cfg->enable_stats = 1;
    cfg->strict_gc_funcs = 1;
}

int gc_init(const GcConfig *cfg) {
    if (g_heap.initialized) return 0;
    memset(&g_heap, 0, sizeof(g_heap));
    bins_init();
    if (cfg) g_heap.cfg = *cfg;
    else gc_default_config(&g_heap.cfg);
    g_heap.root_cap = 1024;
    g_heap.roots = (void **)gc_xmalloc(sizeof(void *) * (size_t)g_heap.root_cap);
    if (!gc_heap_grow(g_heap.cfg.initial_heap)) {
        gc_xfree(g_heap.roots);
        memset(&g_heap, 0, sizeof(g_heap));
        return -1;
    }
    gc_typeinfo_init();
    gc_roots_init();
    gc_policy_init();
    gc_api_boot_defaults();
    g_heap.initialized = 1;
    return 0;
}

void gc_shutdown(void) {
    if (!g_heap.initialized) return;
    gc_barrier_clear_dirty();
    for (GcBlock *b = g_heap.all_objects; b; ) {
        GcBlock *n = b->next_all;
        GcTypeInfo *ti = gc_typeinfo_get(b->header.type_id);
        if (ti && ti->finalizer)
            ti->finalizer(b->payload, ti->finalizer_ud);
        b = n;
    }
    segment_free_all(g_heap.segments);
    gc_xfree(g_heap.roots);
    memset(bin_free, 0, sizeof(bin_free));
    memset(&g_heap, 0, sizeof(g_heap));
}

int gc_is_active(void) {
    return g_heap.initialized;
}
