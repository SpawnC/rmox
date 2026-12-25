//internal.h
#ifndef NCG_GC_INTERNAL_H
#define _POSIX_C_SOURCE 200809L
#define NCG_GC_INTERNAL_H

#include "gc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <time.h>

#define GC_ALIGN 16
#define GC_ALIGN_UP(x) (((x) + (GC_ALIGN - 1)) & ~(size_t)(GC_ALIGN - 1))
#define GC_HEADER_SIZE (sizeof(GcObject))
#define GC_MIN_PAYLOAD 8
#define GC_MAX_ROOTS 65536
#define GC_MAX_FRAME_DEPTH 4096
#define GC_MAX_TYPES 4096
#define GC_MAX_PTR_FIELDS 64
#define GC_SEGMENT_SIZE (2u * 1024u * 1024u)
#define GC_BITMAP_BITS 64

typedef struct GcBlock {
    GcObject header;
    struct GcBlock *next_all;
    struct GcBlock *next_free;
    uint8_t payload[];
} GcBlock;

typedef struct GcSegment {
    uint8_t *base;
    size_t capacity;
    size_t used;
    uint64_t *starts; //one bit per 16 bytes: a live object begins here
    struct GcSegment *next;
} GcSegment;

typedef struct GcTypeInfo {
    int used;
    GcTypeId id;
    size_t size;
    size_t n_offsets;
    size_t offsets[GC_MAX_PTR_FIELDS];
    GcFinalizer finalizer;
    void *finalizer_ud;
} GcTypeInfo;

typedef struct GcRootFrame {
    int start;
    int count;
} GcRootFrame;

typedef struct GcHeap {
    GcConfig cfg;
    GcStats stats;
    int initialized;
    int collecting;
    int gc_func_depth;
    GcSegment *segments;
    GcBlock *all_objects;
    GcBlock *free_list;
    void **roots;
    int root_count;
    int root_cap;
    GcRootFrame frames[GC_MAX_FRAME_DEPTH];
    int frame_depth;
    int frame_root_base[GC_MAX_FRAME_DEPTH];
    GcTypeInfo types[GC_MAX_TYPES];
    size_t heap_used;
    size_t heap_capacity;
    size_t bytes_since_collect;
    size_t live_after_collect;
} GcHeap;

extern GcHeap g_heap;

void *gc_xmalloc(size_t n);
void *gc_xrealloc(void *p, size_t n);
void  gc_xfree(void *p);
void  gc_panic(const char *fmt, ...);
uint64_t gc_now_ns(void);

int  gc_heap_grow(size_t need);
GcBlock *gc_heap_alloc_block(size_t payload);
void gc_heap_link_object(GcBlock *b);
void gc_heap_set_live(GcBlock *b, int live);
void gc_heap_rebuild_free(void);
void gc_heap_unlink_and_free(GcBlock *b);
GcBlock *gc_block_from_payload(void *payload);
GcBlock *gc_find_block_containing(const void *p);
void gc_mark_push_from_barrier(GcBlock *b);
int gc_pointer_in_heap(const void *p);
int gc_heap_validate(void);

void gc_mark_object(GcBlock *b);
void gc_mark_roots(void);
void gc_mark_run(void);

size_t gc_sweep_run(void);

void gc_roots_init(void);
void gc_roots_shutdown(void);

void gc_typeinfo_init(void);
GcTypeInfo *gc_typeinfo_get(GcTypeId id);
void gc_typeinfo_scan(GcBlock *b, void (*visit)(void **slot, void *ud), void *ud);

void gc_policy_init(void);
int  gc_policy_allow_manual(const char *op);

void gc_api_boot_defaults(void);

#endif

void gc_barrier_write(void **slot, void *value);
void *gc_barrier_read(void **slot);
void gc_barrier_clear_dirty(void);
void gc_barrier_mark_dirty(void);
int  gc_barrier_dirty_count(void);

int  gc_debug_count_objects(void);
int  gc_debug_count_marked(void);
void gc_debug_dump(FILE *out);
int  gc_debug_is_payload(void *p);
