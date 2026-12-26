//gc.h
#ifndef NCG_GC_H
#define NCG_GC_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t GcTypeId;
typedef uint32_t GcFlags;

#define GC_FLAG_MARKED     (1u << 0)
#define GC_FLAG_ATOMIC     (1u << 1)
#define GC_FLAG_FINALIZER  (1u << 2)
#define GC_FLAG_PINNED     (1u << 3)
#define GC_FLAG_ARRAY      (1u << 4)

#define GC_TYPE_RAW        0u
#define GC_TYPE_STRING     1u
#define GC_TYPE_ARRAY      2u
#define GC_TYPE_STRUCT     3u
#define GC_TYPE_USER_BASE  64u

typedef struct GcObject {
    size_t   size;
    GcFlags  flags;
    GcTypeId type_id;
    uint32_t reserved;
} GcObject;

typedef void (*GcFinalizer)(void *obj, void *userdata);
typedef void (*GcRootVisitor)(void **slot, void *userdata);
typedef void (*GcFieldVisitor)(void *obj, void **field, void *userdata);

typedef struct GcConfig {
    size_t initial_heap;
    size_t max_heap;
    size_t nursery_size;
    double trigger_ratio;
    int    enable_stats;
    int    strict_gc_funcs;
} GcConfig;

typedef struct GcStats {
    uint64_t allocations;
    uint64_t allocated_bytes;
    uint64_t collections;
    uint64_t freed_objects;
    uint64_t freed_bytes;
    uint64_t live_objects;
    uint64_t live_bytes;
    uint64_t peak_live_bytes;
    uint64_t mark_time_ns;
    uint64_t sweep_time_ns;
} GcStats;

void gc_default_config(GcConfig *cfg);
int  gc_init(const GcConfig *cfg);
void gc_shutdown(void);
int  gc_is_active(void);

void *gc_alloc(size_t size, GcTypeId type_id, GcFlags flags);
void *gc_alloc_array(size_t elem_size, size_t count, GcTypeId type_id);
void *gc_realloc_gc(void *ptr, size_t new_size);
char *gc_strdup(const char *s);
void *gc_object_from_payload(void *payload);
void *gc_payload_from_object(GcObject *obj);

void gc_register_root(void **slot);
void gc_unregister_root(void **slot);
void gc_push_frame(void);
void gc_pop_frame(void);
void gc_frame_root(void **slot);
//conservative stack scan for the current gc function frame.
//lo inclusive, hi exclusive (or either order). Cleared by gc_clear_stack_bounds.
void gc_set_stack_bounds(void *lo, void *hi);
void gc_clear_stack_bounds(void);

void gc_register_type(GcTypeId id, size_t size, const size_t *ptr_offsets, size_t n_offsets, GcFinalizer fin, void *fin_ud);
int  gc_type_known(GcTypeId id);

void gc_collect(void);
void gc_collect_if_needed(void);
void gc_get_stats(GcStats *out);
void gc_reset_stats(void);
void gc_print_stats(void);

void gc_enter_gc_func(void);
void gc_leave_gc_func(void);
int  gc_in_gc_func(void);
int  gc_check_manual_memory(const char *op_name);

void gc_pin(void *payload);
void gc_unpin(void *payload);

size_t gc_heap_used(void);
size_t gc_heap_capacity(void);

#ifdef __cplusplus
}
#endif

#endif
