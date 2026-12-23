#ifndef PI_TABLE_H
#define PI_TABLE_H

#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>

#include "common.h"

#define HT_INIT_CAP 8 /* must be power of two                    */
#define HT_LOAD_NUM 3 /* load-factor numerator   (3/4 = 0.75)    */
#define HT_LOAD_DEN 4 /* load-factor denominator                 */
#define HT_MAX_CAP (1u << 30)
#define HT_MAX_KEY_BYTES (1u << 31)

#define FNV_OFFSET 0xcbf29ce484222325ull
#define FNV_PRIME 0x100000001b3ull

#define HT_REF_EMPTY 0u
#define HT_REF_TOMB UINT32_MAX
#define HT_HOLE UINT32_MAX /* deleted entry in order[] */

static inline uint64_t _fnv_1a(const char *key)
{
    uint64_t h = FNV_OFFSET;
    for (const unsigned char *p = (const unsigned char *)key; *p; p++)
        h = (h ^ *p) * FNV_PRIME;
    return h;
}

/* One bucket. The value is stored inline, right after this 16-byte header. */
typedef struct
{
    uint64_t hash;
    uint32_t key_idx; /* offset into keys_buf                          */
    uint32_t ref;     /* HT_REF_EMPTY, HT_REF_TOMB, or order index + 1 */
} HT_Item;

typedef struct
{
    char *items;         /* capacity * item_stride bytes                */
    char *keys_buf;      /* packed NUL-terminated keys                  */
    uint32_t *order;     /* slot indices in insertion order, or HT_HOLE */
    uint32_t capacity;   /* bucket count, always a power of two         */
    uint32_t size;       /* live entries                                */
    uint32_t used;       /* live + tombstone buckets                    */
    uint32_t order_size; /* entries in order[], including holes         */
    uint32_t keys_used;
    uint32_t keys_cap;
    uint32_t order_cap;
    size_t i_size;
    size_t item_stride; /* header + value, rounded up to 8             */
    uint64_t version;   /* changes whenever the contents change        */
    uint32_t compactions; /* changes when order[] positions move       */
} HT_Table;

#define HT_SLOT(t, i) ((HT_Item *)((t)->items + (size_t)(i) * (t)->item_stride))
#define HT_SLOTVALUE(s) ((void *)((char *)(s) + sizeof(HT_Item)))
#define HT_IS_LIVE(s) ((s)->ref != HT_REF_EMPTY && (s)->ref != HT_REF_TOMB)

HT_Table *ht_create(size_t i_size);
void ht_free(HT_Table *table);

bool ht_put(HT_Table *table, const char *key, const void *value);
bool ht_set(HT_Table *table, const char *key, const void *value);
bool ht_delete(HT_Table *table, const char *key);
bool ht_has(HT_Table *table, const char *key);
int ht_length(HT_Table *table);
bool ht_expand(HT_Table *table);

/* Hash-aware versions: `hash` MUST equal _fnv_1a(key). */
bool ht_putWithHash(HT_Table *table, const char *key, uint64_t hash, const void *value);
bool ht_setWithHash(HT_Table *table, const char *key, uint64_t hash, const void *value);
bool ht_deleteWithHash(HT_Table *table, const char *key, uint64_t hash);

static inline HT_Item *_ht_find(HT_Table *table, const char *key, uint64_t hash)
{
    uint32_t mask = table->capacity - 1;
    uint32_t idx = (uint32_t)(hash & mask);

    /* terminates: the load check always leaves empty buckets */
    for (;;)
    {
        HT_Item *slot = HT_SLOT(table, idx);
        if (slot->ref == HT_REF_EMPTY)
            return NULL;
        if (slot->ref != HT_REF_TOMB && slot->hash == hash &&
            strcmp(table->keys_buf + slot->key_idx, key) == 0)
            return slot;
        idx = (idx + 1) & mask;
    }
}

/* The returned pointer is valid until the next insert or ht_expand. */
static inline void *_ht_getHash(HT_Table *table, const char *key, uint64_t hash)
{
    HT_Item *slot = _ht_find(table, key, hash);
    return slot ? HT_SLOTVALUE(slot) : NULL;
}

static inline void *_ht_get(HT_Table *table, const char *key)
{
    return _ht_getHash(table, key, _fnv_1a(key));
}

/*
 * Iterates in insertion order. Deleting while iterating is safe. An insert
 * may move entries: check _ht_invalidated() before continuing the loop.
 */
typedef struct
{
    const char *key;
    void *value;
    HT_Table *_table;
    uint32_t _order_i;
    uint32_t _compactions;
} HT_Iterator;

static inline HT_Iterator _ht_iterator(HT_Table *table)
{
    HT_Iterator it = {.key = NULL, .value = NULL, ._table = table, ._order_i = 0,
                      ._compactions = table ? table->compactions : 0};
    return it;
}

static inline bool _ht_next(HT_Iterator *it)
{
    HT_Table *t = it->_table;
    while (it->_order_i < t->order_size)
    {
        uint32_t slot_i = t->order[it->_order_i++];
        if (slot_i == HT_HOLE)
            continue;
        HT_Item *slot = HT_SLOT(t, slot_i);
        it->key = t->keys_buf + slot->key_idx;
        it->value = HT_SLOTVALUE(slot);
        return true;
    }
    return false;
}

static inline void _ht_reset(HT_Iterator *it)
{
    it->_order_i = 0;
    it->_compactions = it->_table ? it->_table->compactions : 0;
}

static inline bool _ht_invalidated(const HT_Iterator *it)
{
    return it->_table && it->_compactions != it->_table->compactions;
}

static inline bool _ht_hasNext(HT_Iterator *it)
{
    HT_Table *t = it->_table;
    for (uint32_t i = it->_order_i; i < t->order_size; i++)
        if (t->order[i] != HT_HOLE)
            return true;
    return false;
}

#endif /* PI_TABLE_H */