//runtime/dict.c
#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include <stdlib.h>
#include <string.h>
#define DICT_INIT_CAP 16

typedef struct {
    char *key;
    rmx_int val;
    bool used;
} Entry;

struct RmxDict {
    Entry *entries;
    int capacity;
    int count;
};

static unsigned hash(const char *s) {
    unsigned h = 5381;
    while (*s) h = ((h << 5) + h) + (unsigned char)*s++;
    return h;
}

RmxDict* rmx_dict_new(void) {
    RmxDict *d = malloc(sizeof(RmxDict));
    if (!d) return NULL;
    d->capacity = DICT_INIT_CAP;
    d->count = 0;
    d->entries = calloc((size_t)d->capacity, sizeof(Entry));
    return d;
}

void rmx_dict_free(RmxDict *d) {
    if (!d) return;
    for (int i = 0; i < d->capacity; i++) {
        if (d->entries[i].used) free(d->entries[i].key);
    }
    free(d->entries);
    free(d);
}

static void grow(RmxDict *d) {
    int old_cap = d->capacity;
    Entry *old = d->entries;
    d->capacity *= 2;
    d->entries = calloc((size_t)d->capacity, sizeof(Entry));
    d->count = 0;
    for (int i = 0; i < old_cap; i++) {
        if (old[i].used) {
            rmx_dict_set_str_int(d, old[i].key, old[i].val);
            free(old[i].key);
        }
    }
    free(old);
}

void rmx_dict_set_str_int(RmxDict *d, rmx_string key, rmx_int val) {
    if (!d || !key) return;
    if (d->count * 2 >= d->capacity) grow(d);

    unsigned h = hash(key) % (unsigned)d->capacity;
    for (;;) {
        Entry *e = &d->entries[h];
        if (!e->used) {
            e->key = strdup(key);
            e->val = val;
            e->used = true;
            d->count++;
            return;
        }
        if (strcmp(e->key, key) == 0) {
            e->val = val;
            return;
        }
        h = (h + 1) % (unsigned)d->capacity;
    }
}

rmx_int rmx_dict_get_str_int(RmxDict *d, rmx_string key) {
    if (!d || !key) return 0;
    unsigned h = hash(key) % (unsigned)d->capacity;
    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];
        if (!e->used) return 0;
        if (strcmp(e->key, key) == 0) return e->val;
        h = (h + 1) % (unsigned)d->capacity;
    }
    return 0;
}

bool rmx_dict_has_str(RmxDict *d, rmx_string key) {
    if (!d || !key) return false;
    unsigned h = hash(key) % (unsigned)d->capacity;
    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];
        if (!e->used) return false;
        if (strcmp(e->key, key) == 0) return true;
        h = (h + 1) % (unsigned)d->capacity;
    }
    return false;
}

void rmx_dict_remove_str(RmxDict *d, rmx_string key) {
    if (!d || !key) return;
    unsigned h = hash(key) % (unsigned)d->capacity;
    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];
        if (!e->used) return;
        if (strcmp(e->key, key) == 0) {
            free(e->key);
            e->key = NULL;
            e->used = false;
            d->count--;
            return;
        }
        h = (h + 1) % (unsigned)d->capacity;
    }
}

void rmx_dict_clear(RmxDict *d) {
    if (!d) return;
    for (int i = 0; i < d->capacity; i++) {
        if (d->entries[i].used) {
            free(d->entries[i].key);
            d->entries[i].key = NULL;
            d->entries[i].used = false;
        }
    }
    d->count = 0;
}

rmx_int rmx_dict_size(RmxDict *d) {
    return d ? d->count : 0;
}

static int nth_used(RmxDict *d, rmx_int index, Entry **out) {
    if (!d || index < 0 || index >= d->count) return 0;
    rmx_int seen = 0;
    for (int i = 0; i < d->capacity; i++) {
        if (!d->entries[i].used) continue;
        if (seen == index) {
            if (out) *out = &d->entries[i];
            return 1;
        }
        seen++;
    }
    return 0;
}

const char* rmx_dict_key_at(RmxDict *d, rmx_int index) {
    Entry *e = NULL;
    if (!nth_used(d, index, &e) || !e) return "";
    return e->key ? e->key : "";
}

rmx_int rmx_dict_val_at(RmxDict *d, rmx_int index) {
    Entry *e = NULL;
    if (!nth_used(d, index, &e) || !e) return 0;
    return e->val;
}
