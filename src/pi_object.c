#include <math.h>
#include <string.h>
#include <limits.h>
#ifndef __EMSCRIPTEN__
#ifdef _WIN32
#include <winsock2.h>
#else
#include <unistd.h>
#endif
#endif
#include "pi_object.h"
#include "common.h"

#define CREATE_OBJ(obj, type) (obj *)alloc_object(sizeof(obj), type)

typedef struct
{
    bool occupied;
    uint64_t hash;
    Value value;
} SetItem;

typedef struct SetTable
{
    int size;
    int capacity;
    SetItem *items;
    List *values; /* insertion-order list for indexed access / iteration */
} SetTable;

/* Monotonically increasing runtime object identifier. */
static uint64_t _ID = 1;

Object *alloc_object(size_t size, ObjectType type)
{
    Object *obj = (Object *)malloc(size);
    if (!obj)
        error("[create_obj] Memory allocation failed.");
    obj->type = type;
    obj->id = _ID++;
    obj->is_marked = FALSE;
    obj->in_gcList = FALSE;
    obj->gc_color = GC_WHITE;
    obj->gc_bytes = 0;
    obj->next = NULL;
    return obj;
}

/* FNV-1a hash used by the hash tables and cached on strings. */
uint64_t string_hash(char *chars, size_t length)
{
    uint64_t hash = FNV_OFFSET;
    for (size_t i = 0; i < length; i++)
    {
        hash ^= (uint8_t)chars[i];
        hash *= FNV_PRIME;
    }
    return hash;
}

Object *new_pistring(char *str)
{
    PiString *string = CREATE_OBJ(PiString, OBJ_STRING);
    string->chars = str;
    string->length = strlen(str);
    string->hash = string_hash(str, string->length);
    string->current = 0;
    return (Object *)string;
}

PiString *copy_pistring(char *chars, int length)
{
    PiString *string = CREATE_OBJ(PiString, OBJ_STRING);
    string->length = length;
    string->chars = malloc(length + 1);
    if (!string->chars)
        error("[copy_pistring] Memory allocation failed.");
    memcpy(string->chars, chars, length);
    string->chars[length] = '\0';
    string->hash = string_hash(chars, length);
    string->current = 0;
    return string;
}

Object *new_list(List *items)
{
    PiList *list = CREATE_OBJ(PiList, OBJ_LIST);
    list->items = items;
    list->current = 0;
    list->is_numeric = TRUE;
    for (int i = 0; i < items->size; i++)
    {
        if (!IS_NUM(*(Value *)_list_getAt(items, i)))
        {
            list->is_numeric = FALSE;
            break;
        }
    }
    return (Object *)list;
}

static int _tensor_elemSize(TensorType type)
{
    switch (type)
    {
    case TN_FLOAT32:
        return sizeof(float);
    case TN_FLOAT64:
        return sizeof(double);
    case TN_INT32:
        return sizeof(int32_t);
    case TN_INT64:
        return sizeof(int64_t);
    }
    return sizeof(double);
}

/* Shared constructor used by both zero-init and uninit paths. */
static Object *_new_tensorWithInit(int ndim, int *shape, TensorType type, bool zero_initialize)
{
    if (ndim < 0 || ndim > MAX_TENSOR_DIMS)
        error("[new_tensor] Invalid tensor rank.");

    PiTensor *tensor = CREATE_OBJ(PiTensor, OBJ_TENSOR);
    tensor->type = type;
    tensor->ndim = ndim;
    tensor->size = 1;
    tensor->current = 0;
    tensor->base = NULL;
    tensor->offset = 0;
    tensor->is_dense = 1;
    tensor->is_view = 0;

    size_t shape_count = ndim > 0 ? (size_t)ndim : 1;
    
    tensor->shape   = malloc(sizeof(int) * shape_count);
    tensor->strides = malloc(sizeof(int) * shape_count);
    if (!tensor->shape || !tensor->strides)
        error("[new_tensor] Memory allocation failed.");

    /* Compute total element count, checking for overflow. */
    size_t elem_count = 1;
    for (int i = 0; i < ndim; i++)
    {
        if (shape[i] < 0)
            error("[new_tensor] Tensor shape dimensions must be non-negative.");
        if (shape[i] != 0 && elem_count > (size_t)INT_MAX / (size_t)shape[i])
            error("[new_tensor] Tensor is too large: element count exceeds runtime limit.");
        tensor->shape[i] = shape[i];
        elem_count *= (size_t)shape[i];
    }
    tensor->size = (int)elem_count;

    /* Row-major (C-order) strides. */
    size_t stride = 1;
    for (int i = ndim - 1; i >= 0; i--)
    {
        if (stride > (size_t)INT_MAX)
            error("[new_tensor] Tensor strides exceed runtime limit.");
        tensor->strides[i] = (int)stride;
        stride *= (size_t)shape[i];
    }

    size_t elem_size = (size_t)_tensor_elemSize(type);
    if (elem_count != 0 && elem_size > SIZE_MAX / elem_count)
        error("[new_tensor] Tensor data allocation size overflow.");

    if (elem_count == 0)
        tensor->data.f64 = NULL;
    else if (zero_initialize)
        tensor->data.f64 = calloc(elem_count, elem_size);
    else
        tensor->data.f64 = malloc(elem_count * elem_size);

    if (elem_count != 0 && !tensor->data.f64)
        error("[new_tensor] Data allocation failed.");

    return (Object *)tensor;
}

Object *new_tensor(int ndim, int *shape, TensorType type)
{
    return _new_tensorWithInit(ndim, shape, type, TRUE);
}

Object *new_tensorUninit(int ndim, int *shape, TensorType type)
{
    return _new_tensorWithInit(ndim, shape, type, FALSE);
}

static int _tensor_offset(PiTensor *tensor, int *indices)
{
    int offset = 0;
    for (int i = 0; i < tensor->ndim; i++)
        offset += get_index(indices[i], tensor->shape[i]) * tensor->strides[i];
    return offset;
}

double tensor_getFlat(PiTensor *tensor, int index)
{
    switch (tensor->type)
    {
    case TN_FLOAT32:
        return ((float *)tensor->data.raw)[index];
    case TN_FLOAT64:
        return tensor->data.f64[index];
    case TN_INT32:
        return tensor->data.i32[index];
    case TN_INT64:
        return (double)tensor->data.i64[index];
    }
    return 0.0;
}

void tensor_setFlat(PiTensor *tensor, int index, double value)
{
    switch (tensor->type)
    {
    case TN_FLOAT32:
        ((float *)tensor->data.raw)[index] = (float)value;
        break;
    case TN_FLOAT64:
        tensor->data.f64[index] = value;
        break;
    case TN_INT32:
        tensor->data.i32[index] = (int32_t)value;
        break;
    case TN_INT64:
        tensor->data.i64[index] = (int64_t)value;
        break;
    }
}

double tensor_get(PiTensor *tensor, int *indices)
{
    return tensor_getFlat(tensor, _tensor_offset(tensor, indices));
}

void tensor_set(PiTensor *tensor, int *indices, double value)
{
    tensor_setFlat(tensor, _tensor_offset(tensor, indices), value);
}

Object *tensor_rowAsList(PiTensor *tensor, int row)
{
    List *items = list_create(sizeof(Value));
    if (tensor->ndim == 0)
        return new_list(items);

    int row_size = tensor->size / tensor->shape[0];
    int start = get_index(row, tensor->shape[0]) * row_size;

    for (int i = 0; i < row_size; i++)
    {
        Value value = NEW_NUM(tensor_getFlat(tensor, start + i));
        _list_add(items, &value);
    }

    PiList *list = (PiList *)new_list(items);
    list->is_numeric = TRUE;
    return (Object *)list;
}

Object *new_map(HT_Table *table)
{
    PiMap *map = CREATE_OBJ(PiMap, OBJ_MAP);
    map->table = table;
    map->it = _ht_iterator(table);
    return (Object *)map;
}

Object *new_set(void)
{
    PiSet *set = CREATE_OBJ(PiSet, OBJ_SET);

    SetTable *table = malloc(sizeof(SetTable));
    if (!table)
        error("[new_set] Memory allocation for set table failed.");

    table->size = 0;
    table->capacity = INIT_CAP;
    table->items = calloc((size_t)table->capacity, sizeof(SetItem));
    table->values = list_create(sizeof(Value));
    if (!table->items || !table->values)
        error("[new_set] Memory allocation for set table failed.");

    set->table = table;
    set->current = 0;
    return (Object *)set;
}

/* Returns the slot index for value, or -1 if not present.
 * Centralises the probe loop so set_has and set_remove share one copy. */
static int _set_find(SetTable *table, Value value, uint64_t hash)
{
    int mask = table->capacity - 1;
    int index = (int)(hash & (uint64_t)mask);

    while (table->items[index].occupied)
    {
        if (table->items[index].hash == hash &&
            value_keyEquals(table->items[index].value, value))
            return index;
        index = (index + 1) & mask;
    }
    return -1;
}

/* Insert value into table without a grow check — caller is responsible.
 * append=false skips the values list, used during rehash. */
static void _set_insertRaw(SetTable *table, Value value, uint64_t hash, bool append)
{
    int mask = table->capacity - 1;
    int index = (int)(hash & (uint64_t)mask);

    while (table->items[index].occupied)
    {
        if (table->items[index].hash == hash &&
            value_keyEquals(table->items[index].value, value))
        {
            /* Update in-place; do not add a duplicate to values. */
            table->items[index].value = value;
            return;
        }
        index = (index + 1) & mask;
    }

    table->items[index].occupied = TRUE;
    table->items[index].hash = hash;
    table->items[index].value = value;
    table->size++;
    if (append)
        _list_add(table->values, &value);
}

static void _set_grow(PiSet *set)
{
    SetTable *table = set->table;
    int old_cap = table->capacity;
    SetItem *old_items = table->items;

    table->capacity *= 2;
    table->items = calloc((size_t)table->capacity, sizeof(SetItem));
    if (!table->items)
        error("[set_grow] Memory allocation failed.");

    /* Rehash all occupied slots.  The values list already has the right
     * order, so skip appending (append=false). */
    table->size = 0;
    for (int i = 0; i < old_cap; i++)
    {
        if (old_items[i].occupied)
            _set_insertRaw(table, old_items[i].value, old_items[i].hash, FALSE);
    }
    free(old_items);
}

bool set_add(PiSet *set, Value value)
{
    SetTable *table = set->table;

    /* Grow when load factor exceeds 75%. */
    if ((table->size + 1) * 4 > table->capacity * 3)
        _set_grow(set);

    _set_insertRaw(table, value, value_hash(value), TRUE);
    return TRUE;
}

bool set_has(PiSet *set, Value value)
{
    SetTable *table = set ? set->table : NULL;
    if (!table)
        return FALSE;
    return _set_find(table, value, value_hash(value)) >= 0;
}

bool set_remove(PiSet *set, Value value)
{
    if (!set || !set->table)
        return FALSE;

    SetTable *table = set->table;
    if (_set_find(table, value, value_hash(value)) < 0)
        return FALSE;

    /* Rebuild the table from the ordered values list, skipping the removed
     * element.  This preserves insertion order in the values list. */
    int old_cap = table->capacity;
    SetItem *old_items = table->items;
    List *old_values = table->values;

    table->size = 0;
    table->items = calloc((size_t)old_cap, sizeof(SetItem));
    table->values = list_create(sizeof(Value));
    if (!table->items || !table->values)
        error("[set_remove] Memory allocation failed.");

    for (int i = 0; i < old_values->size; i++)
    {
        Value item = *(Value *)_list_getAt(old_values, i);
        if (!value_keyEquals(item, value))
            _set_insertRaw(table, item, value_hash(item), TRUE);
    }

    free(old_items);
    list_free(old_values);
    set->current = 0;
    return TRUE;
}

int set_size(PiSet *set)
{
    SetTable *table = set ? set->table : NULL;
    return table ? table->size : 0;
}

Value set_get(PiSet *set, int index)
{
    SetTable *table = set ? set->table : NULL;
    if (!table || !table->values || index < 0 || index >= table->values->size)
        return NEW_NIL();
    return *(Value *)_list_getAt(table->values, index);
}

void set_clear(PiSet *set)
{
    if (!set || !set->table)
        return;

    SetTable *table = set->table;
    free(table->items);
    list_free(table->values);

    table->size = 0;
    table->capacity = INIT_CAP;
    table->items = calloc((size_t)table->capacity, sizeof(SetItem));
    table->values = list_create(sizeof(Value));
    if (!table->items || !table->values)
        error("[set_clear] Memory allocation failed.");

    set->current = 0;
}

void set_free(PiSet *set)
{
    if (!set)
        return;
    SetTable *table = set->table;
    if (table)
    {
        free(table->items);
        list_free(table->values);
        free(table);
        set->table = NULL;
    }
    free(set);
}

Object *new_tuple(List *items)
{
    PiTuple *tuple = CREATE_OBJ(PiTuple, OBJ_TUPLE);
    tuple->items = items;
    tuple->current = 0;
    return (Object *)tuple;
}

Object *new_file(FILE *file, char *filename, char *mode)
{
    ObjFile *f = CREATE_OBJ(ObjFile, OBJ_FILE);
    f->fp = file;
    f->filename = filename;
    f->mode = mode;
    f->closed = FALSE;
    return (Object *)f;
}

Object *new_socket(intptr_t handle, int family, int type, int protocol)
{
    PiSocket *socket = CREATE_OBJ(PiSocket, OBJ_SOCKET);
    socket->handle = handle;
    socket->family = family;
    socket->type = type;
    socket->protocol = protocol;
    socket->closed = FALSE;
    return (Object *)socket;
}

void close_socket(PiSocket *socket)
{
    if (!socket || socket->closed)
        return;

#ifndef __EMSCRIPTEN__
#ifdef _WIN32
    closesocket((SOCKET)socket->handle);
#else
    close((int)socket->handle);
#endif
#endif
    socket->closed = TRUE;
}

Object *new_range(double start, double end, double step)
{
    PiRange *range = CREATE_OBJ(PiRange, OBJ_RANGE);
    range->start = start;
    range->end = end;
    range->step = step;
    range->current = start;
    return (Object *)range;
}

Object *new_iterator(Value iterable, PiIteratorType type, Value cursor, bool cycle)
{
    PiIterator *iterator = CREATE_OBJ(PiIterator, OBJ_ITERATOR);
    iterator->iterable = iterable;
    iterator->type = type;
    iterator->cycle = cycle;
    iterator->exhausted = FALSE;

    switch (type)
    {
    case PI_ITER_LIST:
    case PI_ITER_TUPLE:
    case PI_ITER_STRING:
    case PI_ITER_TENSOR:
    case PI_ITER_SET:
        iterator->state.index = 0;
        break;
    case PI_ITER_MAP:
        iterator->state.table = _ht_iterator(AS_MAP(iterable)->table);
        break;
    case PI_ITER_RANGE:
        iterator->state.range_current = AS_RANGE(iterable)->start;
        break;
    case PI_ITER_OBJECT_FIELDS:
        if (IS_CLASS(iterable))
            iterator->state.table = _ht_iterator(AS_CLASS(iterable)->members);
        else if (AS_INSTANCE(iterable)->fields)
            iterator->state.table = _ht_iterator(AS_INSTANCE(iterable)->fields);
        break;
    case PI_ITER_CUSTOM:
        iterator->state.cursor = cursor;
        break;
    }

    return (Object *)iterator;
}

Object *new_slice(double start, double stop, double step)
{
    PiSlice *slice = CREATE_OBJ(PiSlice, OBJ_SLICE);
    slice->start = start;
    slice->stop = stop;
    slice->step = step;
    return (Object *)slice;
}

static inline const char *_map_keyChars(Value key, char **owned)
{
    if (IS_STRING(key))
    {
        *owned = NULL;
        return AS_CSTRING(key);
    }

    *owned = as_string(key);
    return *owned;
}

Value map_get(PiMap *map, Value key)
{
    if (!map)
        return NEW_NIL();

    char *owned = NULL;
    const char *_key = _map_keyChars(key, &owned);

    void *item = _ht_get(map->table, _key);
    Value value = item ? *(Value *)item : NEW_NIL();

    free(owned);
    return value;
}

Value map_getValueByKey(PiMap *map, const char *key)
{
    if (!map || !key)
        return NEW_NIL();

    void *item = _ht_get(map->table, key);
    return item ? *(Value *)item : NEW_NIL();
}

void map_setValueByKey(PiMap *map, const char *key, Value value)
{
    if (!map || !key)
        return;

    ht_put(map->table, key, &value);
}

bool map_has(PiMap *map, Value key)
{
    if (!map)
        return FALSE;

    char *owned = NULL;
    const char *_key = _map_keyChars(key, &owned);

    bool found = _ht_get(map->table, _key) != NULL;

    free(owned);
    return found;
}

bool map_delete(PiMap *map, Value key)
{
    if (!map)
        return FALSE;

    char *owned = NULL;
    const char *_key = _map_keyChars(key, &owned);

    bool removed = ht_delete(map->table, _key);

    free(owned);
    return removed;
}

/* Updates an existing key or inserts a new key into this map. */
void map_set(PiMap *map, Value key, Value value)
{
    if (!map)
        return;

    char *owned = NULL;
    const char *_key = _map_keyChars(key, &owned);

    ht_put(map->table, _key, &value);

    free(owned);
}

int map_size(PiMap *map)
{
    return map ? map->table->size : 0;
}

uint32_t code_hash(uint8_t *code)
{
    uint32_t hash = 2166136261u;
    for (int i = 0; i < 16; i++)
    {
        hash ^= code[i];
        hash *= 16777619u;
    }
    return hash;
}

Object *new_code(List *code)
{
    ObjCode *c = CREATE_OBJ(ObjCode, OBJ_CODE);
    c->hash = code_hash((uint8_t *)code->data);
    c->data = code;
    c->param_names = NULL;
    c->need_args = FALSE;
    c->need_kwargs = FALSE;
    c->method_need_args = FALSE;
    c->method_need_kwargs = FALSE;
    memset(&c->global_cache, 0, sizeof(c->global_cache));
    c->member_cache_count = code->size;
    c->member_caches = calloc((size_t)code->size, sizeof(MemberCache));
    return (Object *)c;
}

Object *new_context(void)
{
    PiContext *ctx = CREATE_OBJ(PiContext, OBJ_CONTEXT);

    ctx->window = NULL;
    ctx->renderer = NULL;
    ctx->gl_context = NULL;
    ctx->width = 0;
    ctx->height = 0;
    ctx->tx = 0;
    ctx->ty = 0;
    ctx->sx = 1;
    ctx->sy = 1;
    ctx->angle = 0;
    ctx->alpha = 1.0f;
    ctx->running = TRUE;
    ctx->cleaned = FALSE;
    ctx->userdata = NULL;
    ctx->image_cache = NULL;
    ctx->frame_callback = NEW_NIL();
    ctx->vm = NULL;
    ctx->_transform_stack = NULL;
    ctx->font = NULL;
    ctx->clip_rect = (SDL_Rect){0, 0, 0, 0};
    ctx->clip_enabled = FALSE;
    ctx->plot_subplots_cleared = FALSE;
    ctx->active_plot3d = NULL;

    return (Object *)ctx;
}

ObjModel3D *new_model3d(PiContext *ctx, void *native)
{
    ObjModel3D *model = CREATE_OBJ(ObjModel3D, OBJ_MODEL3D);
    model->ctx = ctx;
    model->native = native;
    return model;
}

Object *new_chart(PiContext *ctx)
{
    PiChart *chart = CREATE_OBJ(PiChart, OBJ_CHART);
    chart->ctx = ctx;
    chart->series = list_create(VALUE_SIZE);
    chart->colors = list_create(VALUE_SIZE);
    chart->xmin = 0.0;
    chart->xmax = 1.0;
    chart->ymin = 0.0;
    chart->ymax = 1.0;
    chart->has_bounds = FALSE;
    chart->show_grid = TRUE;
    chart->show_axes = TRUE;
    chart->show_ticks = TRUE;
    chart->subplot_rows = 1;
    chart->subplot_cols = 1;
    chart->subplot_index = 1;
    chart->title = NULL;
    chart->xlabel = NULL;
    chart->ylabel = NULL;
    return (Object *)chart;
}

Object *new_chart3d(PiContext *ctx)
{
    PiChart3D *chart = CREATE_OBJ(PiChart3D, OBJ_CHART3D);
    chart->ctx = ctx;
    chart->series = list_create(VALUE_SIZE);
    chart->show_grid = TRUE;
    chart->show_axes = TRUE;
    chart->subplot_rows = 1;
    chart->subplot_cols = 1;
    chart->subplot_index = 1;
    chart->azimuth = -45.0;
    chart->elevation = 28.0;
    chart->distance = 1.0;
    chart->title = NULL;
    chart->xlabel = NULL;
    chart->ylabel = NULL;
    chart->zlabel = NULL;
    chart->depth_buffer = NULL;
    chart->depth_buffer_capacity = 0;
    return (Object *)chart;
}

Object *new_event(const char *type, EventType event_type)
{
    PiEvent *e = CREATE_OBJ(PiEvent, OBJ_EVENT);
    e->type = strdup(type);
    e->event_type = event_type;
    e->x = 0;
    e->y = 0;
    e->dx = 0;
    e->dy = 0;
    e->key = NULL;
    e->button = 0;
    e->pressed = FALSE;
    e->width = 0;
    e->height = 0;
    return (Object *)e;
}

void iter_reset(Object *col)
{
    switch (col->type)
    {
    case OBJ_RANGE:
        ((PiRange *)col)->current = ((PiRange *)col)->start;
        break;
    case OBJ_LIST:
        ((PiList *)col)->current = 0;
        break;
    case OBJ_TENSOR:
        ((PiTensor *)col)->current = 0;
        break;
    case OBJ_STRING:
        ((PiString *)col)->current = 0;
        break;
    case OBJ_TUPLE:
        ((PiTuple *)col)->current = 0;
        break;
    case OBJ_MAP:
        _ht_reset(&((PiMap *)col)->it);
        break;
    case OBJ_CLASS:
        _ht_reset(&((PiClass *)col)->it);
        break;
    case OBJ_INSTANCE:
        if (((PiInstance *)col)->fields)
            _ht_reset(&((PiInstance *)col)->it);
        break;
    case OBJ_SET:
        ((PiSet *)col)->current = 0;
        break;
    default:
        fprintf(stderr, "Object type is not iterable.\n");
        exit(EXIT_FAILURE);
    }
}

bool iter_hasNext(Object *col)
{
    switch (col->type)
    {
    case OBJ_LIST:
    {
        PiList *list = (PiList *)col;
        return list->current < (int)LIST_SIZE(list->items);
    }
    case OBJ_TENSOR:
    {
        PiTensor *t = (PiTensor *)col;
        return t->ndim > 0 && t->current < t->shape[0];
    }
    case OBJ_STRING:
    {
        PiString *str = (PiString *)col;
        return str->current < (int)str->length;
    }
    case OBJ_RANGE:
    {
        PiRange *r = (PiRange *)col;
        return r->step > 0 ? r->current < r->end : r->current > r->end;
    }
    case OBJ_MAP:
        return _ht_hasNext(&((PiMap *)col)->it);
    case OBJ_CLASS:
        return _ht_hasNext(&((PiClass *)col)->it);
    case OBJ_INSTANCE:
        return ((PiInstance *)col)->fields && _ht_hasNext(&((PiInstance *)col)->it);
    case OBJ_SET:
    {
        PiSet *set = (PiSet *)col;
        return set->current < set_size(set);
    }
    case OBJ_TUPLE:
    {
        PiTuple *t = (PiTuple *)col;
        return t->current < (int)LIST_SIZE(t->items);
    }
    default:
        return FALSE;
    }
}

Value iter_next(Object *col)
{
    switch (col->type)
    {
    case OBJ_LIST:
    {
        PiList *list = (PiList *)col;
        return *(Value *)_list_getAt(list->items, list->current++);
    }
    case OBJ_TENSOR:
    {
        PiTensor *tensor = (PiTensor *)col;
        if (tensor->ndim == 1)
        {
            return NEW_NUM(tensor_getFlat(tensor, tensor->current++));
        }
        return NEW_OBJ(tensor_rowAsList(tensor, tensor->current++));
    }
    case OBJ_STRING:
    {
        PiString *str = (PiString *)col;
        char *chars = malloc(2); /* single char + NUL */
        chars[0] = str->chars[str->current++];
        chars[1] = '\0';
        return NEW_OBJ(new_pistring(chars));
    }
    case OBJ_RANGE:
    {
        PiRange *range = (PiRange *)col;
        Value value = NEW_NUM(range->current);
        range->current += range->step;
        return value;
    }
    case OBJ_TUPLE:
    {
        PiTuple *tuple = (PiTuple *)col;
        return *(Value *)_list_getAt(tuple->items, tuple->current++);
    }
    case OBJ_MAP:
    {
        PiMap *map = (PiMap *)col;
        _ht_next(&map->it);
        return *(Value *)map->it.value;
    }
    case OBJ_CLASS:
    {
        PiClass *_class = (PiClass *)col;
        _ht_next(&_class->it);
        return *(Value *)_class->it.value;
    }
    case OBJ_INSTANCE:
    {
        PiInstance *instance = (PiInstance *)col;
        if (!instance->fields)
            return NEW_NIL();
        _ht_next(&instance->it);
        return *(Value *)instance->it.value;
    }
    case OBJ_SET:
    {
        PiSet *set = (PiSet *)col;
        return set_get(set, set->current++);
    }
    default:
        fprintf(stderr, "Invalid col type for iteration.\n");
        exit(EXIT_FAILURE);
    }
}

bool is_iterable(Object *obj)
{
    if (!obj)
        return FALSE;
    switch (obj->type)
    {
    case OBJ_LIST:
    case OBJ_TENSOR:
    case OBJ_STRING:
    case OBJ_RANGE:
    case OBJ_MAP:
    case OBJ_CLASS:
    case OBJ_INSTANCE:
    case OBJ_SET:
    case OBJ_TUPLE:
    case OBJ_ITERATOR:
        return TRUE;
    default:
        return FALSE;
    }
}

int get_index(int index, int length)
{
    if (length <= 0)
        error("Index out of range.");
    if (index < 0)
        index += length;
    if (index < 0 || index >= length)
        error("Index out of range.");
    return index;
}

/* Python-style slice bound normalisation. */
int slice_index(int index, int length, int step)
{
    if (index < 0)
        index += length;

    if (step > 0)
    {
        /* Forward slice: clamp to [0, length]. */
        if (index < 0)
            index = 0;
        if (index > length)
            index = length;
    }
    else
    {
        /* Reverse slice: clamp to [-1, length-1]. */
        if (index < -1)
            index = -1;
        if (index > length - 1)
            index = length - 1;
    }
    return index;
}

static Value _slice_sequence(List *src, int start, int end, int step, bool is_tuple)
{
    List *dst = list_create(sizeof(Value));

    if (step > 0)
    {
        for (int i = start; i < end; i += step)
            _list_add(dst, _list_getAt(src, i));
    }
    else
    {
        for (int i = start; i > end; i += step)
            _list_add(dst, _list_getAt(src, i));
    }

    return is_tuple ? NEW_OBJ(new_tuple(dst)) : NEW_OBJ(new_list(dst));
}

Value get_slice(Object *sequence, double start, double end, double step)
{
    if (step == 0)
    {
        fprintf(stderr, "Slice step cannot be zero.\n");
        exit(EXIT_FAILURE);
    }

    int _step = (int)step;

    switch (sequence->type)
    {
    case OBJ_LIST:
    case OBJ_TUPLE:
    {
        List *src = sequence->type == OBJ_LIST
                        ? ((PiList *)sequence)->items
                        : ((PiTuple *)sequence)->items;
        int size = LIST_SIZE(src);

        int _start = isinf(start) ? (_step > 0 ? 0 : size - 1)
                                  : slice_index((int)start, size, _step);
        int _end = isinf(end) ? (_step > 0 ? size : -1)
                              : slice_index((int)end, size, _step);

        return _slice_sequence(src, _start, _end, _step, sequence->type == OBJ_TUPLE);
    }

    case OBJ_STRING:
    {
        PiString *str = (PiString *)sequence;
        int size = (int)str->length;

        int _start = isinf(start) ? (_step > 0 ? 0 : size - 1)
                                  : slice_index((int)start, size, _step);
        int _end = isinf(end) ? (_step > 0 ? size : -1)
                              : slice_index((int)end, size, _step);

        /* Pre-count exactly how many characters the slice produces so we
         * allocate the right number of bytes (not size+1 for every slice). */
        int count = 0;
        if (_step > 0)
        {
            for (int i = _start; i < _end; i += _step)
                count++;
        }
        else
        {
            for (int i = _start; i > _end; i += _step)
                count++;
        }

        char *buf = malloc((size_t)count + 1);
        if (!buf)
            error("[get_slice] Memory allocation failed.");

        int j = 0;
        if (_step > 0)
        {
            for (int i = _start; i < _end; i += _step)
                buf[j++] = str->chars[i];
        }
        else
        {
            for (int i = _start; i > _end; i += _step)
                buf[j++] = str->chars[i];
        }
        buf[j] = '\0';

        return NEW_OBJ(new_pistring(buf));
    }

    default:
        fprintf(stderr, "Invalid sequence type.\n");
        exit(EXIT_FAILURE);
    }
}
