//* runtime.h
#ifndef RMOX_RUNTIME_H
#define RMOX_RUNTIME_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>


typedef int64_t   rmx_int;
typedef double    rmx_double;
typedef float     rmx_float;
typedef char      rmx_char;
typedef bool      rmx_bool;
typedef void*     rmx_ptr;


typedef char* rmx_string;


void rmx_print(rmx_string s);
void rmx_print_int(rmx_int v);
void rmx_print_str(rmx_string s);
void rmx_printf(const char *fmt, ...);
rmx_string rmx_input(rmx_string prompt);


void* rmx_raw_alloc(size_t size);
void  rmx_raw_free(void *ptr);
void* rmx_raw_realloc(void *ptr, size_t new_size);


#define rmx_alloc(T, count) \
    ((T*)rmx_raw_alloc(sizeof(T) * (size_t)(count)))

#define rmx_free(ptr) rmx_raw_free(ptr)


void* rmx_add(void *ptr, rmx_int offset, size_t elem_size);


#define rmx_null ((void*)0)

bool rmx_is_null(void *ptr);


void rmx_panic(const char *msg);
void rmx_panic_divzero(void);
void rmx_panic_null(void);
void rmx_panic_bounds(rmx_int index, rmx_int size);
void rmx_error(rmx_string msg);


rmx_int rmx_system(rmx_string cmd);
rmx_int rmx_rand(rmx_int max);
void    rmx_end(void);


typedef struct RmxDict RmxDict;

RmxDict*   rmx_dict_new(void);
void       rmx_dict_free(RmxDict *d);
void       rmx_dict_set_str_int(RmxDict *d, rmx_string key, rmx_int val);
rmx_int    rmx_dict_get_str_int(RmxDict *d, rmx_string key);
bool       rmx_dict_has_str(RmxDict *d, rmx_string key);
void       rmx_dict_remove_str(RmxDict *d, rmx_string key);
void       rmx_dict_clear(RmxDict *d);
rmx_int    rmx_dict_size(RmxDict *d);


const char* rmx_dict_key_at(RmxDict *d, rmx_int index);
rmx_int     rmx_dict_val_at(RmxDict *d, rmx_int index);


void rmx_retain(void *obj);
void rmx_release(void *obj);


#define rmx_sizeof(T) ((rmx_int)sizeof(T))

#endif
