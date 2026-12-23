#include <stdlib.h>
#include <string.h>
#include "pi_table.h"

/*
 * Rebuild into new_cap buckets, dropping tombstones, order[] holes and dead keys.
 * The old buffers are returned, not freed: the caller's key or value may point
 * into them.
 */
static bool _rehash(HT_Table *t, uint32_t new_cap, char **old_items, char **old_keys)
{
    size_t live_bytes = 0;
    for (uint32_t i = 0; i < t->order_size; i++)
        if (t->order[i] != HT_HOLE)
            live_bytes += strlen(t->keys_buf + HT_SLOT(t, t->order[i])->key_idx) + 1;

    uint32_t keys_cap = 64;
    while (keys_cap < live_bytes)
        keys_cap *= 2;

    char *items = calloc(new_cap, t->item_stride);
    char *keys = malloc(keys_cap);
    if (!items || !keys)
    {
        free(items);
        free(keys);
        return false;
    }

    uint32_t mask = new_cap - 1, n = 0, off = 0;
    for (uint32_t i = 0; i < t->order_size; i++)
    {
        if (t->order[i] == HT_HOLE)
            continue;
        HT_Item *old = HT_SLOT(t, t->order[i]);
        uint32_t idx = (uint32_t)(old->hash & mask);
        HT_Item *ns;
        while ((ns = (HT_Item *)(items + (size_t)idx * t->item_stride))->ref != HT_REF_EMPTY)
            idx = (idx + 1) & mask;
        memcpy(ns, old, t->item_stride);

        uint32_t len = (uint32_t)strlen(t->keys_buf + old->key_idx) + 1;
        memcpy(keys + off, t->keys_buf + old->key_idx, len);
        ns->key_idx = off;
        off += len;

        t->order[n] = idx; /* safe in place: n <= i */
        ns->ref = ++n;
    }

    if (n != t->order_size) /* holes removed, so positions moved */
        t->compactions++;

    *old_items = t->items;
    *old_keys = t->keys_buf;
    t->items = items;
    t->keys_buf = keys;
    t->keys_cap = keys_cap;
    t->keys_used = off;
    t->capacity = new_cap;
    t->order_size = n;
    t->used = t->size;
    t->version++;
    return true;
}

/* Returns the key's offset in keys_buf, or UINT32_MAX on OOM. */
static uint32_t _append_key(HT_Table *t, const char *key)
{
    uint32_t len = (uint32_t)strlen(key) + 1;
    uint32_t off = t->keys_used;

    if (len > HT_MAX_KEY_BYTES - off)
        return UINT32_MAX;

    if (off + len > t->keys_cap)
    {
        uint32_t cap = t->keys_cap ? t->keys_cap * 2 : 64;
        while (cap < off + len)
            cap *= 2;
        char *nb = malloc(cap);
        if (!nb)
            return UINT32_MAX;
        if (off)
            memcpy(nb, t->keys_buf, off);
        memcpy(nb + off, key, len); /* before free: key may be in keys_buf */
        free(t->keys_buf);
        t->keys_buf = nb;
        t->keys_cap = cap;
    }
    else
        memcpy(t->keys_buf + off, key, len);

    t->keys_used += len;
    return off;
}

static bool _reserve_order(HT_Table *t)
{
    if (t->order_size < t->order_cap)
        return true;
    uint32_t cap = t->order_cap ? t->order_cap * 2 : 8;
    uint32_t *nb = realloc(t->order, cap * sizeof(uint32_t));
    if (!nb)
        return false;
    t->order = nb;
    t->order_cap = cap;
    return true;
}

/* Insert a key that is known to be absent. */
static bool _insert(HT_Table *t, const char *key, uint64_t hash, const void *value)
{
    if (!_reserve_order(t))
        return false;

    uint32_t mask = t->capacity - 1;
    uint32_t idx = (uint32_t)(hash & mask);
    while (HT_IS_LIVE(HT_SLOT(t, idx)))
        idx = (idx + 1) & mask;

    uint32_t key_off = _append_key(t, key);
    if (key_off == UINT32_MAX)
        return false;

    HT_Item *slot = HT_SLOT(t, idx);
    if (slot->ref == HT_REF_EMPTY)
        t->used++;
    slot->hash = hash;
    slot->key_idx = key_off;
    memcpy(HT_SLOTVALUE(slot), value, t->i_size);
    t->order[t->order_size] = idx;
    slot->ref = ++t->order_size;
    t->size++;
    t->version++;
    return true;
}

HT_Table *ht_create(size_t i_size)
{
    HT_Table *t = calloc(1, sizeof(HT_Table));
    if (!t)
        return NULL;

    t->i_size = i_size;
    t->item_stride = (sizeof(HT_Item) + i_size + 7) & ~(size_t)7;
    t->capacity = HT_INIT_CAP;
    t->items = calloc(HT_INIT_CAP, t->item_stride);
    if (!t->items)
    {
        free(t);
        return NULL;
    }
    return t;
}

void ht_free(HT_Table *t)
{
    if (!t)
        return;
    free(t->items);
    free(t->keys_buf);
    free(t->order);
    free(t);
}

bool ht_expand(HT_Table *t)
{
    char *items, *keys;
    if (t->capacity >= HT_MAX_CAP || !_rehash(t, t->capacity * 2, &items, &keys))
        return false;
    free(items);
    free(keys);
    return true;
}

bool ht_setWithHash(HT_Table *t, const char *key, uint64_t hash, const void *value)
{
    HT_Item *slot = _ht_find(t, key, hash);
    if (!slot)
        return false;
    memmove(HT_SLOTVALUE(slot), value, t->i_size);
    t->version++;
    return true;
}

bool ht_putWithHash(HT_Table *t, const char *key, uint64_t hash, const void *value)
{
    if (ht_setWithHash(t, key, hash, value))
        return true; /* update never resizes */

    char *old_items = NULL, *old_keys = NULL;
    bool crowded = (uint64_t)(t->used + 1) * HT_LOAD_DEN > (uint64_t)t->capacity * HT_LOAD_NUM;
    bool holey = t->order_size - t->size > t->size + 8;

    if (crowded || holey)
    {
        uint32_t cap = t->capacity;
        if ((uint64_t)(t->size + 1) * 2 > cap)
            cap *= 2; /* otherwise just clean up at the same size */
        if (cap > HT_MAX_CAP)
            return false;
        if (!_rehash(t, cap, &old_items, &old_keys))
            return false;
    }

    bool ok = _insert(t, key, hash, value);
    free(old_items);
    free(old_keys);
    return ok;
}

bool ht_deleteWithHash(HT_Table *t, const char *key, uint64_t hash)
{
    HT_Item *slot = _ht_find(t, key, hash);
    if (!slot)
        return false;
    t->order[slot->ref - 1] = HT_HOLE; /* O(1), keeps order */
    slot->ref = HT_REF_TOMB;
    t->size--;
    t->version++;
    return true;
}

bool ht_put(HT_Table *t, const char *key, const void *value)
{
    return ht_putWithHash(t, key, _fnv_1a(key), value);
}

bool ht_set(HT_Table *t, const char *key, const void *value)
{
    return ht_setWithHash(t, key, _fnv_1a(key), value);
}

bool ht_delete(HT_Table *t, const char *key)
{
    return t && key && ht_deleteWithHash(t, key, _fnv_1a(key));
}

bool ht_has(HT_Table *t, const char *key)
{
    return _ht_get(t, key) != NULL;
}

int ht_length(HT_Table *t)
{
    return (int)t->size;
}