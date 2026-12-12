//hashmap.c
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct NcgHmEntry {
    char *key;
    void *val;
    struct NcgHmEntry *next;
} NcgHmEntry;

typedef struct NcgHashMap {
    NcgHmEntry **buckets;
    size_t nbuckets;
    size_t count;
} NcgHashMap;

static uint32_t ncg_hash_str(const char *s) {
    uint32_t h = 2166136261u;
    if (!s) return h;
    for (; *s; s++) {
        h ^= (uint8_t)*s;
        h *= 16777619u;
    }
    return h;
}

NcgHashMap *ncg_hm_create(size_t buckets) {
    NcgHashMap *m = (NcgHashMap *)calloc(1, sizeof(NcgHashMap));
    if (!m) return NULL;
    m->nbuckets = buckets ? buckets : 64;
    m->buckets = (NcgHmEntry **)calloc(m->nbuckets, sizeof(NcgHmEntry *));
    if (!m->buckets) { free(m); return NULL; }
    return m;
}

void ncg_hm_destroy(NcgHashMap *m) {
    if (!m) return;
    for (size_t i = 0; i < m->nbuckets; i++) {
        NcgHmEntry *e = m->buckets[i];
        while (e) {
            NcgHmEntry *n = e->next;
            free(e->key);
            free(e);
            e = n;
        }
    }
    free(m->buckets);
    free(m);
}

int ncg_hm_put(NcgHashMap *m, const char *key, void *val) {
    if (!m || !key) return -1;
    uint32_t h = ncg_hash_str(key) % (uint32_t)m->nbuckets;
    for (NcgHmEntry *e = m->buckets[h]; e; e = e->next) {
        if (strcmp(e->key, key) == 0) {
            e->val = val;
            return 0;
        }
    }
    NcgHmEntry *e = (NcgHmEntry *)calloc(1, sizeof(NcgHmEntry));
    if (!e) return -1;
    size_t n = strlen(key) + 1;
    e->key = (char *)malloc(n);
    if (!e->key) { free(e); return -1; }
    memcpy(e->key, key, n);
    e->val = val;
    e->next = m->buckets[h];
    m->buckets[h] = e;
    m->count++;
    return 0;
}

void *ncg_hm_get(NcgHashMap *m, const char *key) {
    if (!m || !key) return NULL;
    uint32_t h = ncg_hash_str(key) % (uint32_t)m->nbuckets;
    for (NcgHmEntry *e = m->buckets[h]; e; e = e->next)
        if (strcmp(e->key, key) == 0) return e->val;
    return NULL;
}

int ncg_hm_remove(NcgHashMap *m, const char *key) {
    if (!m || !key) return -1;
    uint32_t h = ncg_hash_str(key) % (uint32_t)m->nbuckets;
    NcgHmEntry **pp = &m->buckets[h];
    while (*pp) {
        if (strcmp((*pp)->key, key) == 0) {
            NcgHmEntry *e = *pp;
            *pp = e->next;
            free(e->key);
            free(e);
            m->count--;
            return 0;
        }
        pp = &(*pp)->next;
    }
    return -1;
}

size_t ncg_hm_count(const NcgHashMap *m) {
    return m ? m->count : 0;
}
