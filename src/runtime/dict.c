//dict.c
//Role: string-keyed integer dictionary implementation.

#define _POSIX_C_SOURCE 200809L

#include "runtime.h"

#include <stdlib.h>
#include <string.h>

#define DICT_INIT_CAP 16

// Entry states: 0 empty, 1 used, 2 deleted.
enum {
    E_EMPTY = 0,
    E_USED = 1,
    E_TOMB = 2
};

typedef struct {
    char *key;
    rmx_int val;
    int state;
} Entry;

struct RmxDict {
    Entry *entries;
    int capacity;
    int count;
};

static unsigned hash(const char *s) {
    unsigned h = 5381;

    while (*s) {
        h = ((h << 5) + h) + (unsigned char)*s++;
    }

    return h;
}

RmxDict *rmx_dict_new(void) {
    RmxDict *d = malloc(sizeof(RmxDict));

    if (!d) {
        return NULL;
    }

    d->capacity = DICT_INIT_CAP;
    d->count = 0;
    d->entries = calloc((size_t)d->capacity, sizeof(Entry));

    if (!d->entries) {
        free(d);
        return NULL;
    }

    return d;
}

void rmx_dict_free(RmxDict *d) {
    if (!d) {
        return;
    }

    if (d->entries) {
        for (int i = 0; i < d->capacity; i++) {
            if (d->entries[i].state == E_USED) {
                free(d->entries[i].key);
            }
        }

        free(d->entries);
    }

    free(d);
}

static int grow(RmxDict *d) {
    int old_cap = d->capacity;
    Entry *old = d->entries;
    int new_cap = old_cap * 2;
    Entry *neu = calloc((size_t)new_cap, sizeof(Entry));

    if (!neu) {
        return 0;
    }

    d->entries = neu;
    d->capacity = new_cap;
    d->count = 0;

    for (int i = 0; i < old_cap; i++) {
        if (old[i].state == E_USED) {
            rmx_dict_set_str_int(d, old[i].key, old[i].val);
            free(old[i].key);
        }
    }

    free(old);
    return 1;
}

void rmx_dict_set_str_int(RmxDict *d, rmx_string key, rmx_int val) {
    if (!d || !key || !d->entries) {
        return;
    }

    if (d->count * 2 >= d->capacity) {
        if (!grow(d)) {
            return;
        }
    }

    unsigned h = hash(key) % (unsigned)d->capacity;
    int first_tomb = -1;

    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];

        if (e->state == E_EMPTY) {
            int slot = (first_tomb >= 0) ? first_tomb : (int)h;
            Entry *t = &d->entries[slot];
            char *k = strdup(key);

            if (!k) {
                return;
            }

            t->key = k;
            t->val = val;
            t->state = E_USED;
            d->count++;
            return;
        }

        if (e->state == E_TOMB && first_tomb < 0) {
            first_tomb = (int)h;
        }

        if (e->state == E_USED && e->key && strcmp(e->key, key) == 0) {
            e->val = val;
            return;
        }

        h = (h + 1) % (unsigned)d->capacity;
    }

    if (first_tomb >= 0) {
        Entry *t = &d->entries[first_tomb];
        char *k = strdup(key);

        if (!k) {
            return;
        }

        t->key = k;
        t->val = val;
        t->state = E_USED;
        d->count++;
    }
}

rmx_int rmx_dict_get_str_int(RmxDict *d, rmx_string key) {
    if (!d || !key || !d->entries) {
        return 0;
    }

    unsigned h = hash(key) % (unsigned)d->capacity;

    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];

        if (e->state == E_EMPTY) {
            return 0;
        }

        if (e->state == E_USED && e->key && strcmp(e->key, key) == 0) {
            return e->val;
        }

        h = (h + 1) % (unsigned)d->capacity;
    }

    return 0;
}

bool rmx_dict_has_str(RmxDict *d, rmx_string key) {
    if (!d || !key || !d->entries) {
        return false;
    }

    unsigned h = hash(key) % (unsigned)d->capacity;

    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];

        if (e->state == E_EMPTY) {
            return false;
        }

        if (e->state == E_USED && e->key && strcmp(e->key, key) == 0) {
            return true;
        }

        h = (h + 1) % (unsigned)d->capacity;
    }

    return false;
}

void rmx_dict_remove_str(RmxDict *d, rmx_string key) {
    if (!d || !key || !d->entries) {
        return;
    }

    unsigned h = hash(key) % (unsigned)d->capacity;

    for (int i = 0; i < d->capacity; i++) {
        Entry *e = &d->entries[h];

        if (e->state == E_EMPTY) {
            return;
        }

        if (e->state == E_USED && e->key && strcmp(e->key, key) == 0) {
            free(e->key);
            e->key = NULL;
            e->state = E_TOMB;
            d->count--;
            return;
        }

        h = (h + 1) % (unsigned)d->capacity;
    }
}

void rmx_dict_clear(RmxDict *d) {
    if (!d || !d->entries) {
        return;
    }

    for (int i = 0; i < d->capacity; i++) {
        if (d->entries[i].state == E_USED) {
            free(d->entries[i].key);
        }

        d->entries[i].key = NULL;
        d->entries[i].state = E_EMPTY;
    }

    d->count = 0;
}

rmx_int rmx_dict_size(RmxDict *d) {
    return d ? d->count : 0;
}
