#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pi_vm.h"
#include "pi_tensor.h"
#include "common.h"

#define CREATE_OBJ(obj, type) (obj *)alloc_object(sizeof(obj), type)

typedef struct
{
    char *buffer;
    size_t length;
    size_t capacity;
} TensorStringBuilder;

static void _tensor_sbAppend(TensorStringBuilder *sb, const char *text)
{
    size_t text_length = strlen(text);
    size_t needed = sb->length + text_length + 1;
    if (needed > sb->capacity)
    {
        size_t capacity = sb->capacity ? sb->capacity * 2 : 64;
        if (capacity < needed)
            capacity = needed;
        char *buffer = realloc(sb->buffer, capacity);
        if (!buffer)
            error("[tensor_format] Out of memory.");
        sb->buffer = buffer;
        sb->capacity = capacity;
    }

    memcpy(sb->buffer + sb->length, text, text_length + 1);
    sb->length += text_length;
}

static void _tensor_sbInit(TensorStringBuilder *sb, const char *seed)
{
    sb->buffer = NULL;
    sb->length = 0;
    sb->capacity = 0;
    _tensor_sbAppend(sb, seed);
}

static bool _tensor_shouldPrintIndex(PiTensor *tensor, int dim, int index)
{
    return tensor->shape[dim] <= 10 || index < 3 ||
           index >= tensor->shape[dim] - 3;
}

static void _tensor_appendIndent(TensorStringBuilder *sb, int count)
{
    for (int i = 0; i < count; i++)
        _tensor_sbAppend(sb, " ");
}

static void _tensor_appendValues(TensorStringBuilder *sb, PiTensor *tensor,
                                 int dim, int *indices)
{
    if (dim == tensor->ndim)
    {
        double value = tensor_get(tensor, indices);
        if (tensor->type == TN_BOOL)
            _tensor_sbAppend(sb, value != 0.0 ? "true" : "false");
        else
        {
            char *item = value_formatNumber(value);
            _tensor_sbAppend(sb, item);
            free(item);
        }
        return;
    }

    _tensor_sbAppend(sb, "[");
    bool wrote = FALSE;
    bool ellipsis = FALSE;
    for (int i = 0; i < tensor->shape[dim]; i++)
    {
        if (!_tensor_shouldPrintIndex(tensor, dim, i))
        {
            if (!ellipsis)
            {
                if (wrote)
                {
                    if (dim == tensor->ndim - 1)
                        _tensor_sbAppend(sb, ", ");
                    else
                    {
                        _tensor_sbAppend(sb, ",\n");
                        _tensor_appendIndent(sb, 8 + dim);
                    }
                }
                _tensor_sbAppend(sb, "...");
                wrote = TRUE;
                ellipsis = TRUE;
            }
            continue;
        }
        if (wrote)
        {
            if (dim == tensor->ndim - 1)
                _tensor_sbAppend(sb, ", ");
            else
            {
                _tensor_sbAppend(sb, ",\n");
                _tensor_appendIndent(sb, 8 + dim);
            }
        }
        indices[dim] = i;
        _tensor_appendValues(sb, tensor, dim + 1, indices);
        wrote = TRUE;
    }
    _tensor_sbAppend(sb, "]");
}

bool tensor_equals(PiTensor *left, PiTensor *right)
{
    if (left->type != right->type || left->ndim != right->ndim ||
        left->size != right->size)
        return FALSE;
    for (int i = 0; i < left->ndim; i++)
        if (left->shape[i] != right->shape[i])
            return FALSE;
    for (int i = 0; i < left->size; i++)
        if (fabs(tensor_getFlat(left, i) - tensor_getFlat(right, i)) >= 1e-9)
            return FALSE;
    return TRUE;
}

int tensor_compare(PiTensor *left, PiTensor *right)
{
    if (left->ndim != right->ndim)
        return left->ndim > right->ndim ? 1 : -1;
    for (int i = 0; i < left->ndim; i++)
        if (left->shape[i] != right->shape[i])
            return left->shape[i] > right->shape[i] ? 1 : -1;
    for (int i = 0; i < left->size; i++)
    {
        int comparison = value_compareNumbers(tensor_getFlat(left, i),
                                              tensor_getFlat(right, i));
        if (comparison != 0)
            return comparison;
    }
    return 0;
}

const char *tensor_typeName(TensorType type)
{
    static const char *names[] = {
        "float32", "float64", "int32", "int64", "bool", "float16",
        "int8", "uint8", "int16"};
    return type >= TN_FLOAT32 && type <= TN_INT16 ? names[type] : "unknown";
}

bool tensor_isFloatType(TensorType type)
{
    return type == TN_FLOAT16 || type == TN_FLOAT32 || type == TN_FLOAT64;
}

bool tensor_isIntegerType(TensorType type)
{
    return type == TN_INT8 || type == TN_UINT8 || type == TN_INT16 ||
           type == TN_INT32 || type == TN_INT64;
}

char *tensor_format(PiTensor *tensor)
{
    TensorStringBuilder sb;
    _tensor_sbInit(&sb, "tensor(");
    int indices[MAX_TENSOR_DIMS] = {0};

    _tensor_appendValues(&sb, tensor, 0, indices);

    _tensor_sbAppend(&sb, ", dtype=");
    _tensor_sbAppend(&sb, tensor_typeName(tensor->type));
    _tensor_sbAppend(&sb, ", shape=(");

    for (int i = 0; i < tensor->ndim; i++)
    {
        if (i)
            _tensor_sbAppend(&sb, ", ");
        char dimension[32];
        snprintf(dimension, sizeof(dimension), "%d", tensor->shape[i]);
        _tensor_sbAppend(&sb, dimension);
    }

    if (tensor->ndim == 1)
        _tensor_sbAppend(&sb, ",");
    _tensor_sbAppend(&sb, "))");

    return sb.buffer;
}

// clang-format off
static int _tensor_elemSize(TensorType type)
{
    switch (type)
    {
        case TN_FLOAT16: return sizeof(uint16_t);
        case TN_FLOAT32: return sizeof(float);
        case TN_FLOAT64: return sizeof(double);
        case TN_INT8:    return sizeof(int8_t);
        case TN_UINT8:   return sizeof(uint8_t);
        case TN_INT16:   return sizeof(int16_t);
        case TN_INT32:   return sizeof(int32_t);
        case TN_INT64:   return sizeof(int64_t);
        case TN_BOOL:    return sizeof(uint8_t);
    }
    return sizeof(double);
}

static float _tensor_halfToFloat(uint16_t half)
{
    uint32_t sign = (uint32_t)(half & 0x8000) << 16;
    uint32_t exponent = (half >> 10) & 0x1f;
    uint32_t fraction = half & 0x03ff;
    uint32_t bits;
    if (exponent == 0)
    {
        if (fraction == 0)
            bits = sign;
        else
        {
            exponent = 113;
            while ((fraction & 0x0400) == 0)
            {
                fraction <<= 1;
                exponent--;
            }
            bits = sign | (exponent << 23) | ((fraction & 0x03ff) << 13);
        }
    }
    else if (exponent == 31)
        bits = sign | 0x7f800000 | (fraction << 13);
    else
        bits = sign | ((exponent + 112) << 23) | (fraction << 13);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint16_t _tensor_floatToHalf(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    uint32_t sign = (bits >> 16) & 0x8000;
    int exponent = (int)((bits >> 23) & 0xff) - 127 + 15;
    uint32_t fraction = bits & 0x7fffff;
    if (exponent <= 0)
    {
        if (exponent < -10)
            return (uint16_t)sign;
        fraction = (fraction | 0x800000) >> (1 - exponent);
        return (uint16_t)(sign | ((fraction + 0x1000) >> 13));
    }
    if (exponent >= 31)
        return (uint16_t)(sign | 0x7c00 | (fraction ? 0x0200 : 0));
    return (uint16_t)(sign | ((uint32_t)exponent << 10) |
                      ((fraction + 0x1000) >> 13));
}

static inline void *_tensor_rawData(const PiTensor *tensor)
{
    const PiTensor *root = tensor->base ? tensor->base : tensor;
    return root->data.raw;
}

static inline double _tensor_loadRaw(TensorType type, const void *data, int64_t i)
{
    switch (type)
    {
        case TN_FLOAT16: return _tensor_halfToFloat(((const uint16_t *)data)[i]);
        case TN_FLOAT32: return ((const float *)data)[i];
        case TN_FLOAT64: return ((const double *)data)[i];
        case TN_INT8:    return ((const int8_t *)data)[i];
        case TN_UINT8:   return ((const uint8_t *)data)[i];
        case TN_INT16:   return ((const int16_t *)data)[i];
        case TN_INT32:   return ((const int32_t *)data)[i];
        case TN_INT64:   return (double)((const int64_t *)data)[i];
        case TN_BOOL:    return ((const uint8_t *)data)[i] != 0;
    }
    return 0.0;
}

static inline void _tensor_storeRaw(TensorType type, void *data, int64_t i, double v)
{
    switch (type)
    {
        case TN_FLOAT16: ((uint16_t *)data)[i] = _tensor_floatToHalf((float)v); break;
        case TN_FLOAT32: ((float *)data)[i]   = (float)v;   break;
        case TN_FLOAT64: ((double *)data)[i]  = v;          break;
        case TN_INT8:    ((int8_t *)data)[i]  = (int8_t)v;  break;
        case TN_UINT8:   ((uint8_t *)data)[i] = (uint8_t)v; break;
        case TN_INT16:   ((int16_t *)data)[i] = (int16_t)v; break;
        case TN_INT32:   ((int32_t *)data)[i] = (int32_t)v; break;
        case TN_INT64:   ((int64_t *)data)[i] = (int64_t)v; break;
        case TN_BOOL:    ((uint8_t *)data)[i] = v != 0.0;   break;
    }
}

static bool _tensor_isContiguous(int ndim, const int *shape, const int *strides)
{
    int64_t expected = 1;
    for (int i = ndim - 1; i >= 0; i--)
    {
        if (shape[i] == 1)
            continue;
        if (strides[i] != expected)
            return FALSE;
        expected *= shape[i];
    }
    return TRUE;
}

#define TN_POOL_MIN_BYTES   ((size_t)64 * 1024)
#define TN_POOL_MAX_BLOCKS  32
#define TN_POOL_MAX_BYTES   ((size_t)64 * 1024 * 1024)

typedef struct
{
    void *ptr;
    size_t bytes;
} TensorPoolBlock;

static TensorPoolBlock tensor_pool[TN_POOL_MAX_BLOCKS];
static int pool_count = 0;
static size_t pool_bytes = 0;

static void *_tensor_dataAlloc(size_t bytes, bool zero)
{
    if (bytes >= TN_POOL_MIN_BYTES)
    {
        int best = -1;
        for (int i = 0; i < pool_count; i++)
        {
            size_t have = tensor_pool[i].bytes;
            if (have >= bytes && have <= bytes * 2 &&
                (best < 0 || have < tensor_pool[best].bytes))
                best = i;
        }
        if (best >= 0)
        {
            void *ptr = tensor_pool[best].ptr;
            pool_bytes -= tensor_pool[best].bytes;
            tensor_pool[best] = tensor_pool[--pool_count];
            if (zero)
                memset(ptr, 0, bytes);
            return ptr;
        }
    }
    return zero ? calloc(1, bytes) : malloc(bytes);
}

static void _tensor_dataRelease(void *ptr, size_t bytes)
{
    if (!ptr)
        return;
    if (bytes >= TN_POOL_MIN_BYTES &&
        pool_count < TN_POOL_MAX_BLOCKS &&
        pool_bytes + bytes <= TN_POOL_MAX_BYTES)
    {
        tensor_pool[pool_count].ptr = ptr;
        tensor_pool[pool_count].bytes = bytes;
        pool_count++;
        pool_bytes += bytes;
        return;
    }
    free(ptr);
}

/* Returns every pooled block to the OS. Call it at shutdown, or from the GC
 * when the process is under memory pressure. (Add a prototype to pi_tensor.h
 * if you want to call it from other files.) */
void tensor_poolTrim(void)
{
    for (int i = 0; i < pool_count; i++)
        free(tensor_pool[i].ptr);
    pool_count = 0;
    pool_bytes = 0;
}

static Object *_new_tensorWithInit(int ndim, int *shape, TensorType type,
                                   bool zero_initialize)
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

    tensor->shape = malloc(sizeof(int) * shape_count);
    tensor->strides = malloc(sizeof(int) * shape_count);

    if (!tensor->shape || !tensor->strides)
        error("[new_tensor] Memory allocation failed.");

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
    else 
        tensor->data.f64 = (double *)_tensor_dataAlloc(elem_count * elem_size,
                                                       zero_initialize);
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

Object *new_tensorView(PiTensor *source, int ndim, const int *shape,
                       const int *strides, int64_t offset)
{
    if (!source || ndim < 0 || ndim > MAX_TENSOR_DIMS)
        error("[new_tensorView] Invalid tensor view.");

    PiTensor *root = source->base ? source->base : source;
    PiTensor *view = CREATE_OBJ(PiTensor, OBJ_TENSOR);

    view->data = root->data;
    view->base = root;
    view->offset = offset;
    view->type = source->type;
    view->ndim = ndim;
    view->size = 1;
    view->current = 0;
    view->is_dense = 0;
    view->is_view = 1;

    size_t shape_count = ndim > 0 ? (size_t)ndim : 1;

    view->shape = malloc(sizeof(int) * shape_count);
    view->strides = malloc(sizeof(int) * shape_count);

    if (!view->shape || !view->strides)
        error("[new_tensorView] Memory allocation failed.");

    size_t size = 1;
    for (int i = 0; i < ndim; i++)
    {
        if (shape[i] < 0 || (shape[i] != 0 && size > (size_t)INT_MAX / (size_t)shape[i]))
            error("[new_tensorView] Invalid tensor view shape.");
        view->shape[i] = shape[i];
        view->strides[i] = strides[i];
        size *= (size_t)shape[i];
    }
    view->size = (int)size;

    view->is_dense = (size == 0) || _tensor_isContiguous(ndim, view->shape, view->strides);
    return (Object *)view;
}

static int64_t _tensor_offset(PiTensor *tensor, int *indices)
{
    int64_t offset = tensor->offset;
    for (int i = 0; i < tensor->ndim; i++)
        offset += get_index(indices[i], tensor->shape[i]) * tensor->strides[i];
    return offset;
}

// clang-format off
static double _tensor_getStorage(PiTensor *tensor, int64_t index)
{
    PiTensor *root = tensor->base ? tensor->base : tensor;

    switch (tensor->type)
    {
        case TN_FLOAT16: return _tensor_halfToFloat(root->data.f16[index]);
        case TN_FLOAT32: return ((float *)root->data.raw)[index];
        case TN_FLOAT64: return root->data.f64[index];
        case TN_INT8:    return root->data.i8[index];
        case TN_UINT8:   return root->data.u8[index];
        case TN_INT16:   return root->data.i16[index];
        case TN_INT32:   return root->data.i32[index];
        case TN_INT64:   return (double)root->data.i64[index];
        case TN_BOOL:    return root->data.u8[index] != 0;
    }

    return 0.0;
}

// clang-format off
static void _tensor_setStorage(PiTensor *tensor, int64_t index, double value)
{
    PiTensor *root = tensor->base ? tensor->base : tensor;
    switch (tensor->type)
    {
        case TN_FLOAT16: root->data.f16[index] = _tensor_floatToHalf((float)value); break;
        case TN_FLOAT32: ((float *)root->data.raw)[index] = (float)value; break;
        case TN_FLOAT64: root->data.f64[index] = value;                   break;
        case TN_INT8:    root->data.i8[index] = (int8_t)value;            break;
        case TN_UINT8:   root->data.u8[index] = (uint8_t)value;           break;
        case TN_INT16:   root->data.i16[index] = (int16_t)value;          break;
        case TN_INT32:   root->data.i32[index] = (int32_t)value;          break;
        case TN_INT64:   root->data.i64[index] = (int64_t)value;          break;
        case TN_BOOL:    root->data.u8[index] = value != 0.0;             break;
    }
}

double tensor_getFlat(PiTensor *tensor, int index)
{
    int64_t storage_index = tensor->offset;
    if (tensor->is_dense)
        storage_index += index;
    else
    {
        for (int dim = tensor->ndim - 1; dim >= 0; dim--)
        {
            int coordinate = index % tensor->shape[dim];
            index /= tensor->shape[dim];
            storage_index += (int64_t)coordinate * tensor->strides[dim];
        }
    }
    return _tensor_getStorage(tensor, storage_index);
}

void tensor_setFlat(PiTensor *tensor, int index, double value)
{
    int64_t storage_index = tensor->offset;
    if (tensor->is_dense)
        storage_index += index;
    else
    {
        for (int dim = tensor->ndim - 1; dim >= 0; dim--)
        {
            int coordinate = index % tensor->shape[dim];
            index /= tensor->shape[dim];
            storage_index += (int64_t)coordinate * tensor->strides[dim];
        }
    }
    _tensor_setStorage(tensor, storage_index, value);
}

double tensor_get(PiTensor *tensor, int *indices)
{
    return _tensor_getStorage(tensor, _tensor_offset(tensor, indices));
}

void tensor_set(PiTensor *tensor, int *indices, double value)
{
    _tensor_setStorage(tensor, _tensor_offset(tensor, indices), value);
}


typedef struct
{
    int ndim;
    int shape[MAX_TENSOR_DIMS];
    int coord[MAX_TENSOR_DIMS];
    int64_t stride[2][MAX_TENSOR_DIMS];
    int64_t off[2];
} TensorWalker;

static void _tensor_walkSetSlot(TensorWalker *w, int slot, const PiTensor *t)
{
    for (int d = 0; d < MAX_TENSOR_DIMS; d++)
        w->stride[slot][d] = 0;
    w->off[slot] = 0;
    if (!t)
        return;

    w->off[slot] = t->offset;
    int shift = w->ndim - t->ndim; /* leading axes the source lacks: stride 0 */
    for (int i = 0; i < t->ndim; i++)
        w->stride[slot][i + shift] = t->shape[i] == 1 ? 0 : t->strides[i];
}

static void _tensor_walkInit(TensorWalker *w, int ndim, const int *shape,
                             const PiTensor *a, const PiTensor *b)
{
    w->ndim = ndim;
    for (int d = 0; d < ndim; d++)
    {
        w->shape[d] = shape[d];
        w->coord[d] = 0;
    }
    _tensor_walkSetSlot(w, 0, a);
    _tensor_walkSetSlot(w, 1, b);
}

/* Row layout of a walk: `rows` iterations of the outer axes, each followed by
 * a tight loop of `inner` elements stepping by s0 / s1. Requires size > 0. */
static inline void _tensor_walkLayout(const TensorWalker *w, int64_t size,
                                      int64_t *rows, int *inner,
                                      int64_t *s0, int64_t *s1)
{
    if (w->ndim == 0)
    {
        *rows = 1;
        *inner = 1;
        *s0 = 0;
        *s1 = 0;
        return;
    }
    *inner = w->shape[w->ndim - 1];
    *rows = size / *inner;
    *s0 = w->stride[0][w->ndim - 1];
    *s1 = w->stride[1][w->ndim - 1];
}

/* Advance the odometer over every axis EXCEPT the innermost one. */
static inline void _tensor_walkNextRow(TensorWalker *w)
{
    for (int d = w->ndim - 2; d >= 0; d--)
    {
        w->off[0] += w->stride[0][d];
        w->off[1] += w->stride[1][d];
        if (++w->coord[d] < w->shape[d])
            return;
        w->off[0] -= w->stride[0][d] * w->shape[d];
        w->off[1] -= w->stride[1][d] * w->shape[d];
        w->coord[d] = 0;
    }
}

static Object *_tensor_firstAxisView(PiTensor *tensor, int index)
{
    int row = get_index(index, tensor->shape[0]);
    int64_t offset = tensor->offset +
                     (int64_t)row * tensor->strides[0];
    return new_tensorView(tensor, tensor->ndim - 1, tensor->shape + 1,
                          tensor->strides + 1, offset);
}

void tensor_iterReset(PiTensor *tensor)
{
    tensor->current = 0;
}

bool tensor_iterHasNext(PiTensor *tensor)
{
    return tensor->ndim > 0 && tensor->current < tensor->shape[0];
}

Value tensor_iterNext(PiTensor *tensor)
{
    return NEW_OBJ(_tensor_firstAxisView(tensor, tensor->current++));
}

bool tensor_iterNextAt(VM *vm, PiTensor *tensor, size_t *index, Value *out)
{
    if (tensor->ndim == 0 || *index >= (size_t)tensor->shape[0])
        return FALSE;
    int row = (int)(*index)++;
    *out = NEW_OBJ(add_obj(vm, _tensor_firstAxisView(tensor, row)));
    return TRUE;
}

bool tensor_isTruthy(PiTensor *tensor)
{
    return tensor->size > 0;
}

bool tensor_isScalar(PiTensor *tensor)
{
    return tensor->ndim == 0;
}

double tensor_scalarValue(PiTensor *tensor)
{
    return tensor_getFlat(tensor, 0);
}

Object *tensor_copy(PiTensor *tensor)
{
    PiTensor *copy = (PiTensor *)new_tensorUninit(tensor->ndim, tensor->shape, tensor->type);
    if (tensor->size == 0)
        return (Object *)copy;

    if (tensor->is_dense)
    {
        size_t elem_size = (size_t)_tensor_elemSize(tensor->type);
        const char *source = (const char *)_tensor_rawData(tensor) +
                             (size_t)tensor->offset * elem_size;
        memcpy(copy->data.raw, source, (size_t)tensor->size * elem_size);
        return (Object *)copy;
    }

    TensorWalker w;
    _tensor_walkInit(&w, tensor->ndim, tensor->shape, tensor, NULL);
    int64_t rows, s0, s1;
    int inner;
    _tensor_walkLayout(&w, tensor->size, &rows, &inner, &s0, &s1);
    const void *src_raw = _tensor_rawData(tensor);
    void *dst_raw = copy->data.raw;

#define TN_GATHER(T)                                                       \
    do {                                                                   \
        const T *s = (const T *)src_raw;                                   \
        T *d = (T *)dst_raw;                                               \
        int64_t pos = 0;                                                   \
        for (int64_t row = 0; row < rows; row++) {                         \
            int64_t o = w.off[0];                                          \
            for (int j = 0; j < inner; j++, o += s0)                       \
                d[pos++] = s[o];                                           \
            _tensor_walkNextRow(&w);                                       \
        }                                                                  \
    } while (0)

    switch (tensor->type)
    {
        case TN_FLOAT16: TN_GATHER(uint16_t); break;
        case TN_FLOAT32: TN_GATHER(float);   break;
        case TN_FLOAT64: TN_GATHER(double);  break;
        case TN_INT8:    TN_GATHER(int8_t);  break;
        case TN_UINT8:   TN_GATHER(uint8_t); break;
        case TN_INT16:   TN_GATHER(int16_t); break;
        case TN_INT32:   TN_GATHER(int32_t); break;
        case TN_INT64:   TN_GATHER(int64_t); break;
        case TN_BOOL:    TN_GATHER(uint8_t); break;
    }
#undef TN_GATHER

    return (Object *)copy;
}

size_t tensor_gcBytes(PiTensor *tensor)
{
    size_t dimensions = tensor->ndim > 0 ? (size_t)tensor->ndim : 1;
    return sizeof(*tensor) + dimensions * sizeof(int) * 2 +
           (tensor->is_view ? 0 : (size_t)tensor->size * _tensor_elemSize(tensor->type));
}

PiTensor *tensor_gcBase(PiTensor *tensor)
{
    return tensor->base;
}

void tensor_destroy(PiTensor *tensor)
{
    if (!tensor->is_view)
        _tensor_dataRelease(tensor->data.raw,
                            (size_t)tensor->size * (size_t)_tensor_elemSize(tensor->type));

    free(tensor->shape);
    free(tensor->strides);
}


#define TN_ARITH_SWITCH(op, LOOP)                                          \
    switch (op)                                                            \
    {                                                                      \
        case 0:  LOOP(l + r);                          break;              \
        case 1:  LOOP(l - r);                          break;              \
        case 2:  LOOP(l * r);                          break;              \
        case 3:  LOOP(r == 0.0 ? INFINITY : l / r);    break;              \
        case 7:  LOOP(pow(l, r));                      break;              \
        default: LOOP(NAN);                            break;              \
    }

#define TN_COMPARE_SWITCH(op, LOOP)                                        \
    switch (op)                                                            \
    {                                                                      \
        case 0:  LOOP(l == r);                         break;              \
        case 1:  LOOP(l != r);                         break;              \
        case 2:  LOOP(l > r);                          break;              \
        case 3:  LOOP(l < r);                          break;              \
        case 4:  LOOP(l >= r);                         break;              \
        default: LOOP(l <= r);                         break;              \
    }

#define TN_MASK_SWITCH(op, LOOP)                                           \
    if ((op) == 8) { LOOP((l != 0.0) && (r != 0.0)); }                     \
    else           { LOOP((l != 0.0) || (r != 0.0)); }

static void _tensor_denseF64(double *restrict out, const double *a,
                             const double *b, int64_t n, int op)
{
#define TN_DENSE_LOOP(EXPR)                                                \
    for (int64_t i = 0; i < n; i++) {                                      \
        double l = a[i], r = b[i];                                         \
        (void)l; (void)r;                                                   \
        out[i] = (EXPR);                                                   \
    }
    TN_ARITH_SWITCH(op, TN_DENSE_LOOP)
#undef TN_DENSE_LOOP
}

static void _tensor_scalarF64(double *restrict out, const double *a,
                              double s, int64_t n, int op, bool scalar_left)
{
#define TN_SCALAR_LOOP(EXPR)                                               \
    if (scalar_left) {                                                     \
        for (int64_t i = 0; i < n; i++) {                                  \
            double l = s, r = a[i];                                        \
            (void)l; (void)r;                                              \
            out[i] = (EXPR);                                               \
        }                                                                  \
    } else {                                                               \
        for (int64_t i = 0; i < n; i++) {                                  \
            double l = a[i], r = s;                                        \
            (void)l; (void)r;                                              \
            out[i] = (EXPR);                                               \
        }                                                                  \
    }
    TN_ARITH_SWITCH(op, TN_SCALAR_LOOP)
#undef TN_SCALAR_LOOP
}

/* A source operand for the general kernel: a tensor's raw buffer, or a
 * constant scalar. */
typedef struct
{
    const void *data;
    TensorType type;
    bool is_scalar;
    double scalar;
} TensorSrc;

static void _tensor_srcInit(TensorSrc *s, const PiTensor *t, double scalar)
{
    s->is_scalar = (t == NULL);
    s->scalar = scalar;
    s->data = t ? _tensor_rawData(t) : NULL;
    s->type = t ? t->type : TN_FLOAT64;
}

static inline double _tensor_srcLoad(const TensorSrc *s, int64_t offset)
{
    return s->is_scalar ? s->scalar : _tensor_loadRaw(s->type, s->data, offset);
}

typedef enum
{
    TN_FAMILY_ARITH,
    TN_FAMILY_COMPARE,
    TN_FAMILY_MASK
} TensorOpFamily;

static void _tensor_rowF64(double *restrict o, const double *a, int64_t sa,
                           const double *b, int64_t sb, int n, int op)
{
#define TN_ROW_LOOP(EXPR)                                                        \
    if (sa == 1 && sb == 1) {                                                    \
        for (int i = 0; i < n; i++) {                                            \
            double l = a[i], r = b[i];                                           \
            (void)l; (void)r;                                                   \
            o[i] = (EXPR);                                                       \
        }                                                                        \
    } else if (sb == 0) {                                                        \
        const double r = b[0];                                                   \
        (void)r;                                                                 \
        if (sa == 1) {                                                           \
            for (int i = 0; i < n; i++) { double l = a[i]; (void)l; o[i] = (EXPR); }      \
        } else {                                                                 \
            for (int i = 0; i < n; i++) { double l = a[i * sa]; (void)l; o[i] = (EXPR); } \
        }                                                                        \
    } else if (sa == 0) {                                                        \
        const double l = a[0];                                                   \
        (void)l;                                                                 \
        if (sb == 1) {                                                           \
            for (int i = 0; i < n; i++) { double r = b[i]; (void)r; o[i] = (EXPR); }      \
        } else {                                                                 \
            for (int i = 0; i < n; i++) { double r = b[i * sb]; (void)r; o[i] = (EXPR); } \
        }                                                                        \
    } else {                                                                     \
        for (int i = 0; i < n; i++) {                                            \
            double l = a[i * sa], r = b[i * sb];                                 \
            (void)l; (void)r;                                                     \
            o[i] = (EXPR);                                                       \
        }                                                                        \
    }
    TN_ARITH_SWITCH(op, TN_ROW_LOOP)
#undef TN_ROW_LOOP
}

static void _tensor_elementwiseF64(PiTensor *result,
                                   const PiTensor *left_t, double left_s,
                                   const PiTensor *right_t, double right_s,
                                   int op)
{
    TensorWalker w;
    _tensor_walkInit(&w, result->ndim, result->shape, left_t, right_t);

    int64_t rows, s0, s1;
    int inner;
    _tensor_walkLayout(&w, result->size, &rows, &inner, &s0, &s1);

    /* a scalar operand: point at a local double; its strides are already 0 */
    const double *pa = left_t  ? (const double *)_tensor_rawData(left_t)  : &left_s;
    const double *pb = right_t ? (const double *)_tensor_rawData(right_t) : &right_s;
    double *out = result->data.f64;

    for (int64_t row = 0; row < rows; row++)
    {
        _tensor_rowF64(out, pa + w.off[0], s0, pb + w.off[1], s1, inner, op);
        out += inner;
        _tensor_walkNextRow(&w);
    }
}

/* General element-wise kernel (handles ANY dtype, strides, views, scalars and
 * broadcasting). `result` must be a fresh dense tensor whose shape is the
 * broadcast shape. A NULL tensor means "use the matching scalar".
 *
 * Cost per element: two strided loads, one op, one store; the offsets move
 * by constant strides inside the inner loop (no div/mod, no coordinate
 * projection, no switch(op)). */
static void _tensor_elementwise(PiTensor *result,
                                const PiTensor *left_t, double left_s,
                                const PiTensor *right_t, double right_s,
                                TensorOpFamily family, int op)
{
    if (result->size == 0)
        return;


    if (family == TN_FAMILY_ARITH && result->type == TN_FLOAT64 &&
        (!left_t  || left_t->type  == TN_FLOAT64) &&
        (!right_t || right_t->type == TN_FLOAT64))
    {
        _tensor_elementwiseF64(result, left_t, left_s, right_t, right_s, op);
        return;
    }

    TensorSrc ls, rs;
    _tensor_srcInit(&ls, left_t, left_s);
    _tensor_srcInit(&rs, right_t, right_s);

    TensorWalker w;
    _tensor_walkInit(&w, result->ndim, result->shape, left_t, right_t);

    int64_t rows, s0, s1;
    int inner;
    _tensor_walkLayout(&w, result->size, &rows, &inner, &s0, &s1);

    void *out = result->data.raw;
    TensorType out_type = result->type;

#define TN_WALK(EXPR)                                                      \
    do {                                                                   \
        int64_t pos = 0;                                                   \
        for (int64_t row = 0; row < rows; row++) {                         \
            int64_t o0 = w.off[0], o1 = w.off[1];                          \
            for (int j = 0; j < inner; j++, o0 += s0, o1 += s1, pos++) {   \
                double l = _tensor_srcLoad(&ls, o0);                       \
                double r = _tensor_srcLoad(&rs, o1);                       \
                (void)l; (void)r;                                           \
                _tensor_storeRaw(out_type, out, pos, (EXPR));              \
            }                                                              \
            _tensor_walkNextRow(&w);                                       \
        }                                                                  \
    } while (0)

    switch (family)
    {
        case TN_FAMILY_ARITH:   TN_ARITH_SWITCH(op, TN_WALK)   break;
        case TN_FAMILY_COMPARE: TN_COMPARE_SWITCH(op, TN_WALK) break;
        case TN_FAMILY_MASK:    TN_MASK_SWITCH(op, TN_WALK)    break;
    }
#undef TN_WALK
}

PiTensor *tensor_scalarBinary(PiTensor *tensor, double scalar, int op,
                              bool scalar_left)
{
    
    PiTensor *result = (PiTensor *)new_tensorUninit(tensor->ndim, tensor->shape,
                                                    tensor->type);
    if (result->size == 0)
        return result;
    if (tensor->type == TN_FLOAT64 && tensor->is_dense)
    {
        
        const double *a = (const double *)_tensor_rawData(tensor) + tensor->offset;
        _tensor_scalarF64(result->data.f64, a, scalar, result->size, op, scalar_left);
    }
    else if (scalar_left)
        /* general path: any dtype / strided view. The scalar side is a NULL slot. */
        _tensor_elementwise(result, NULL, scalar, tensor, 0.0, TN_FAMILY_ARITH, op);
    else
        _tensor_elementwise(result, tensor, 0.0, NULL, scalar, TN_FAMILY_ARITH, op);
    return result;
}

static bool _tensor_broadcastShape(PiTensor *left, PiTensor *right, int *ndim, int *shape)
{
    if (left->ndim > MAX_TENSOR_DIMS || right->ndim > MAX_TENSOR_DIMS)
        return FALSE;

    *ndim = left->ndim > right->ndim ? left->ndim : right->ndim;
    for (int i = 0; i < *ndim; i++)
    {
        int li = left->ndim - *ndim + i;
        int ri = right->ndim - *ndim + i;
        int ldim = li < 0 ? 1 : left->shape[li];
        int rdim = ri < 0 ? 1 : right->shape[ri];

        if (ldim != rdim && ldim != 1 && rdim != 1)
            return FALSE;

        shape[i] = ldim == 1 ? rdim : ldim;
    }
    return TRUE;
}

static bool _tensor_sameShape(const PiTensor *a, const PiTensor *b)
{
    if (a->ndim != b->ndim)
        return FALSE;
    for (int i = 0; i < a->ndim; i++)
        if (a->shape[i] != b->shape[i])
            return FALSE;
    return TRUE;
}

TensorStatus tensor_broadcastBinary(PiTensor *left, PiTensor *right, int op,
                                    PiTensor **out_result)
{
    if (!out_result)
        return TN_STATUS_INVALID_OPERANDS;
    *out_result = NULL;

    if (!left || !right)
        return TN_STATUS_INVALID_OPERANDS;

    int shape[MAX_TENSOR_DIMS];
    int ndim = 0;

    if (!_tensor_broadcastShape(left, right, &ndim, shape))
        return TN_STATUS_SHAPE_MISMATCH;

    PiTensor *result = (PiTensor *)new_tensorUninit(ndim, shape, TN_FLOAT64);

    if (result->size > 0)
    {
        if (left->type == TN_FLOAT64 && right->type == TN_FLOAT64 &&
            left->is_dense && right->is_dense && _tensor_sameShape(left, right))
        {
            
            const double *a = (const double *)_tensor_rawData(left) + left->offset;
            const double *b = (const double *)_tensor_rawData(right) + right->offset;
            _tensor_denseF64(result->data.f64, a, b, result->size, op);
        }
        else
            _tensor_elementwise(result, left, 0.0, right, 0.0, TN_FAMILY_ARITH, op);        
    }

    *out_result = result;
    return TN_STATUS_OK;
}

static TensorStatus _tensor_binaryShape(TensorBinaryOperand left,
                                        TensorBinaryOperand right,
                                        int *ndim, int *shape)
{
    if (left.tensor && right.tensor)
    {
        return _tensor_broadcastShape(left.tensor, right.tensor, ndim, shape)
                   ? TN_STATUS_OK
                   : TN_STATUS_SHAPE_MISMATCH;
    }

    PiTensor *tensor = left.tensor ? left.tensor : right.tensor;
    if (!tensor)
        return TN_STATUS_INVALID_OPERANDS;
    if (tensor->ndim > MAX_TENSOR_DIMS)
        return TN_STATUS_SHAPE_MISMATCH;

    *ndim = tensor->ndim;
    for (int axis = 0; axis < *ndim; axis++)
        shape[axis] = tensor->shape[axis];
    return TN_STATUS_OK;
}

TensorStatus tensor_compareBinary(TensorBinaryOperand left,
                                  TensorBinaryOperand right, int op,
                                  PiTensor **out_result)
{
    if (!out_result)
        return TN_STATUS_INVALID_OPERANDS;
    *out_result = NULL;

    int ndim = 0;
    int shape[MAX_TENSOR_DIMS] = {0};
    TensorStatus status = _tensor_binaryShape(left, right, &ndim, shape);
    if (status != TN_STATUS_OK)
        return status;

    PiTensor *result = (PiTensor *)new_tensorUninit(ndim, shape, TN_BOOL);
    _tensor_elementwise(result, left.tensor, left.scalar,
                        right.tensor, right.scalar, TN_FAMILY_COMPARE, op);
    *out_result = result;
    return TN_STATUS_OK;
}

TensorStatus tensor_maskBinary(TensorBinaryOperand left,
                               TensorBinaryOperand right, int op,
                               PiTensor **out_result)
{
    if (!out_result)
        return TN_STATUS_INVALID_OPERANDS;
    *out_result = NULL;

    if ((left.tensor && left.tensor->type != TN_BOOL) ||
        (right.tensor && right.tensor->type != TN_BOOL))
        return TN_STATUS_INVALID_OPERANDS;

    int ndim = 0;
    int shape[MAX_TENSOR_DIMS] = {0};
    TensorStatus status = _tensor_binaryShape(left, right, &ndim, shape);
    if (status != TN_STATUS_OK)
        return status;

    PiTensor *result = (PiTensor *)new_tensorUninit(ndim, shape, TN_BOOL);
    _tensor_elementwise(result, left.tensor, left.scalar,
                        right.tensor, right.scalar, TN_FAMILY_MASK, op);
    *out_result = result;
    return TN_STATUS_OK;
}


typedef struct TensorSliceSpec
{
    int start;
    int end;
    int step;
    int count;
} TensorSliceSpec;

static int _tensor_sliceBound(int length, double value, int sign)
{
    if (value < 0)
        value += length;

    if (sign > 0)
    {
        if (value < 0)
            return 0;
        if (value > length)
            return length;
        return (int)value;
    }

    if (value < -1)
        return -1;
    if (value >= length)
        return length - 1;
    return (int)value;
}

typedef enum
{
    TN_INDEX_INT,
    TN_INDEX_SLICE,
    TN_INDEX_NEW_AXIS,
    TN_INDEX_ARRAY
} TensorIndexKind;

typedef struct
{
    TensorIndexKind kind;

    int input_axis;
    int index;

    TensorSliceSpec slice;

    int array_ndim;
    int array_shape[MAX_TENSOR_DIMS];
    int array_size;
    int *array_values;
    
} TensorIndexSelector;

typedef struct
{
    TensorIndexSelector selectors[MAX_TENSOR_DIMS * 2];

    int selector_count;
    int output_ndim;
    int output_shape[MAX_TENSOR_DIMS];
    int advanced_ndim;

    bool advanced;
    bool full_mask;

    int *full_mask_positions;
    int full_mask_count;
} TensorIndexPlan;

static void _tensor_listIndexInfo(VM *vm, PiList *list, int depth,
                                  int *ndim, int *shape, int *kind)
{
    if (depth >= MAX_TENSOR_DIMS)
        vm_error(vm, "Tensor index array has too many dimensions.");

    shape[depth] = list->items->size;
    if (list->items->size == 0)
    {
        *ndim = depth + 1;
        return;
    }

    Value first = LIST_AT(list->items, 0);
    if (IS_LIST(first))
    {
        int child_ndim = 0;
        int child_shape[MAX_TENSOR_DIMS] = {0};
        _tensor_listIndexInfo(vm, AS_LIST(first), depth + 1,
                              &child_ndim, child_shape, kind);
        for (int i = 1; i < list->items->size; i++)
        {
            Value child = LIST_AT(list->items, i);
            int current_ndim = 0;
            int current_shape[MAX_TENSOR_DIMS] = {0};
            if (!IS_LIST(child))
                vm_error(vm, "Tensor index array must be rectangular.");
            _tensor_listIndexInfo(vm, AS_LIST(child), depth + 1,
                                  &current_ndim, current_shape, kind);
            if (current_ndim != child_ndim)
                vm_error(vm, "Tensor index array must be rectangular.");
            for (int axis = 0; axis < child_ndim; axis++)
            {
                if (current_shape[axis] != child_shape[axis])
                    vm_error(vm, "Tensor index array must be rectangular.");
            }
        }
        *ndim = child_ndim;
        for (int axis = depth + 1; axis < child_ndim; axis++)
            shape[axis] = child_shape[axis];
        return;
    }

    *ndim = depth + 1;
    for (int i = 0; i < list->items->size; i++)
    {
        Value item = LIST_AT(list->items, i);
        int item_kind;
        if (IS_BOOL(item))
            item_kind = 2;
        else if (IS_NUM(item))
            item_kind = 1;
        else
            vm_error(vm, "Tensor index arrays must contain only numbers or booleans.");

        if (*kind != 0 && *kind != item_kind)
            vm_error(vm, "Tensor index arrays cannot mix numbers and booleans.");
        *kind = item_kind;
    }
}

static void _tensor_listIndexFill(VM *vm, PiList *list, int *values, int *position)
{
    for (int i = 0; i < list->items->size; i++)
    {
        Value item = LIST_AT(list->items, i);
        if (IS_LIST(item))
            _tensor_listIndexFill(vm, AS_LIST(item), values, position);
        else
        {
            if (IS_BOOL(item))
                values[*position] = AS_BOOL(item) ? 1 : 0;
            else
            {
                double number = AS_NUM(item);
                if (!isfinite(number) || number != trunc(number) ||
                    number < INT_MIN || number > INT_MAX)
                    vm_error(vm, "Tensor indices must be integers.");
                values[*position] = (int)number;
            }
            (*position)++;
        }
    }
}

static int _tensor_indexArraySize(VM *vm, int ndim, const int *shape)
{
    size_t size = 1;
    for (int axis = 0; axis < ndim; axis++)
    {
        if (shape[axis] < 0 ||
            (shape[axis] != 0 && size > (size_t)INT_MAX / (size_t)shape[axis]))
            vm_error(vm, "Tensor index array is too large.");
        size *= (size_t)shape[axis];
    }
    return (int)size;
}

static void _tensor_readIndexArray(VM *vm, Value value,
                                   TensorIndexSelector *selector, int *kind)
{
    if (IS_TENSOR(value))
    {
        PiTensor *array = AS_TENSOR(value);
        if (array->ndim > MAX_TENSOR_DIMS)
            vm_error(vm, "Tensor index array has too many dimensions.");
        selector->array_ndim = array->ndim;

        for (int axis = 0; axis < array->ndim; axis++)
            selector->array_shape[axis] = array->shape[axis];

        *kind = array->type == TN_BOOL ? 2 : 1;

        selector->array_size = array->size;
        selector->array_values = malloc(sizeof(int) * (size_t)(array->size > 0 ? array->size : 1));

        if (!selector->array_values)
            vm_error(vm, "Memory allocation failed while reading tensor indices.");
        for (int i = 0; i < array->size; i++)
        {
            double item = tensor_getFlat(array, i);
            if (*kind == 1 && (!isfinite(item) || item != trunc(item) ||
                              item < INT_MIN || item > INT_MAX))
                vm_error(vm, "Tensor indices must be integers.");
            selector->array_values[i] = (int)item;
        }
        return;
    }

    PiList *list = AS_LIST(value);

    int ndim = 0;
    int kind_value = 0;

    _tensor_listIndexInfo(vm, list, 0, &ndim, selector->array_shape, &kind_value);

    selector->array_ndim = ndim;
    selector->array_size = _tensor_indexArraySize(vm, ndim, selector->array_shape);
    selector->array_values = malloc(sizeof(int) * (size_t)(selector->array_size > 0 ? selector->array_size : 1));

    if (!selector->array_values)
        vm_error(vm, "Memory allocation failed while reading tensor indices.");
    int position = 0;
    _tensor_listIndexFill(vm, list, selector->array_values, &position);
    *kind = kind_value == 0 ? 1 : kind_value;
}

static int _tensor_indexValue(VM *vm, double value, int length)
{
    if (!isfinite(value) || value != trunc(value) || value < INT_MIN || value > INT_MAX)
        vm_error(vm, "Tensor indices must be integers.");
    int index = (int)value;
    if (index < 0)
        index += length;
    if (index < 0 || index >= length)
        vm_error(vm, "Tensor index is out of bounds.");
    return index;
}

static TensorSliceSpec _tensor_makeSlice(VM *vm, int length, double start,
                                         double stop, double step)
{
    if (step == 0.0    || !isfinite(step) || step != trunc(step) ||
        step < INT_MIN || step > INT_MAX)
        vm_error(vm, "Tensor slice step must be a non-zero integer.");

    TensorSliceSpec slice;
    slice.step = (int)step;
    int sign = slice.step > 0 ? 1 : -1;
    if (isinf(start))
        slice.start = sign > 0 ? 0 : length - 1;
    else
    {
        if (!isfinite(start) || start != trunc(start))
            vm_error(vm, "Tensor slice bounds must be integers.");
        slice.start = _tensor_sliceBound(length, start, sign);
    }
    if (isinf(stop))
        slice.end = sign > 0 ? length : -1;
    else
    {
        if (!isfinite(stop) || stop != trunc(stop))
            vm_error(vm, "Tensor slice bounds must be integers.");
        slice.end = _tensor_sliceBound(length, stop, sign);
    }

    if (sign > 0)
        slice.count = slice.start < slice.end
                          ? (int)(1 + ((int64_t)slice.end - slice.start - 1) / slice.step)
                          : 0;
    else
        slice.count = slice.start > slice.end
                          ? (int)(1 + ((int64_t)slice.start - slice.end - 1) / -(int64_t)slice.step)
                          : 0;
    return slice;
}

static void _tensor_freeIndexPlan(TensorIndexPlan *plan)
{
    for (int i = 0; i < plan->selector_count; i++)
        free(plan->selectors[i].array_values);
    free(plan->full_mask_positions);
}

static void _tensor_addSliceSelector(TensorIndexPlan *plan, int input_axis,
                                     TensorSliceSpec slice)
{
    TensorIndexSelector *selector = &plan->selectors[plan->selector_count++];
    memset(selector, 0, sizeof(*selector));
    selector->kind = TN_INDEX_SLICE;
    selector->input_axis = input_axis;
    selector->slice = slice;
}

static void _tensor_buildIndexPlan(VM *vm, PiTensor *tensor, int index_count,
                                   Value *indices, TensorIndexPlan *plan)
{
    memset(plan, 0, sizeof(*plan));
    if (index_count > MAX_TENSOR_DIMS * 2)
        vm_error(vm, "Too many tensor indices.");

    int ellipsis_count = 0;
    int consumed = 0;
    for (int i = 0; i < index_count; i++)
    {
        Value index = indices[i];
        if (IS_NIL(index))
            continue;
        if (IS_NUM(index) && isnan(AS_NUM(index)))
        {
            ellipsis_count++;
            continue;
        }
        consumed++;
    }
    if (ellipsis_count > 1 || consumed > tensor->ndim)
        vm_error(vm, "Invalid number of tensor indices.");

    int ellipsis_fill = tensor->ndim - consumed;
    int input_axis = 0;
    for (int i = 0; i < index_count; i++)
    {
        Value value = indices[i];
        if (IS_NIL(value))
        {
            TensorIndexSelector *selector = &plan->selectors[plan->selector_count++];
            memset(selector, 0, sizeof(*selector));
            selector->kind = TN_INDEX_NEW_AXIS;
            selector->input_axis = -1;
            continue;
        }
        if (IS_NUM(value) && isnan(AS_NUM(value)))
        {
            for (int n = 0; n < ellipsis_fill; n++)
            {
                TensorSliceSpec slice = _tensor_makeSlice(vm, tensor->shape[input_axis],
                                                          INFINITY, INFINITY, 1.0);
                _tensor_addSliceSelector(plan, input_axis++, slice);
            }
            continue;
        }

        TensorIndexSelector *selector = &plan->selectors[plan->selector_count++];
        memset(selector, 0, sizeof(*selector));
        selector->input_axis = input_axis;
        if (IS_NUM(value))
        {
            selector->kind = TN_INDEX_INT;
            selector->index = _tensor_indexValue(vm, AS_NUM(value), tensor->shape[input_axis]);
        }
        else if (IS_OBJ_TYPE(value, OBJ_SLICE))
        {
            PiSlice *slice = AS_SLICE(value);
            selector->kind = TN_INDEX_SLICE;
            selector->slice = _tensor_makeSlice(vm, tensor->shape[input_axis],
                                                slice->start, slice->stop, slice->step);
        }
        else if (IS_OBJ_TYPE(value, OBJ_RANGE))
        {
            PiRange *range = AS_RANGE(value);
            selector->kind = TN_INDEX_SLICE;
            selector->slice = _tensor_makeSlice(vm, tensor->shape[input_axis],
                                                range->start, range->end, range->step);
        }
        else if (IS_TENSOR(value) || IS_LIST(value))
        {
            selector->kind = TN_INDEX_ARRAY;
            int array_kind = 0;
            _tensor_readIndexArray(vm, value, selector, &array_kind);
            if (array_kind == 2)
            {
                if (selector->array_ndim == tensor->ndim)
                {
                    bool matches = index_count == 1;
                    for (int axis = 0; axis < tensor->ndim; axis++)
                        matches = matches && selector->array_shape[axis] == tensor->shape[axis];
                    if (matches)
                    {
                        plan->full_mask = true;
                        for (int j = 0; j < selector->array_size; j++)
                            plan->full_mask_count += selector->array_values[j] != 0;
                        plan->full_mask_positions = malloc(sizeof(int) *
                            (size_t)(plan->full_mask_count > 0 ? plan->full_mask_count : 1));
                        if (!plan->full_mask_positions)
                            vm_error(vm, "Memory allocation failed while reading tensor mask.");
                        int position = 0;
                        for (int j = 0; j < selector->array_size; j++)
                        {
                            if (selector->array_values[j])
                                plan->full_mask_positions[position++] = j;
                        }
                        free(selector->array_values);
                        selector->array_values = NULL;
                        return;
                    }
                }
                if (selector->array_ndim != 1 ||
                    selector->array_size != tensor->shape[input_axis])
                    vm_error(vm, "Boolean tensor indices must match the selected axis or the full tensor shape.");
                int count = 0;
                for (int j = 0; j < selector->array_size; j++)
                    count += selector->array_values[j] != 0;
                int *positions = malloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
                if (!positions)
                    vm_error(vm, "Memory allocation failed while reading tensor mask.");
                int position = 0;
                for (int j = 0; j < selector->array_size; j++)
                {
                    if (selector->array_values[j])
                        positions[position++] = j;
                }
                free(selector->array_values);
                selector->array_values = positions;
                selector->array_ndim = 1;
                selector->array_shape[0] = count;
                selector->array_size = count;
            }
            else
            {
                for (int j = 0; j < selector->array_size; j++)
                    selector->array_values[j] = _tensor_indexValue(
                        vm, selector->array_values[j], tensor->shape[input_axis]);
            }
            plan->advanced = true;
        }
        else
            vm_error(vm, "Unsupported tensor index type.");

        input_axis++;
    }

    while (input_axis < tensor->ndim)
    {
        TensorSliceSpec slice = _tensor_makeSlice(vm, tensor->shape[input_axis],
                                                  INFINITY, INFINITY, 1.0);
        _tensor_addSliceSelector(plan, input_axis++, slice);
    }

    for (int i = 0; i < plan->selector_count; i++)
    {
        TensorIndexSelector *selector = &plan->selectors[i];
        if (selector->kind == TN_INDEX_ARRAY &&
            selector->array_ndim > plan->advanced_ndim)
            plan->advanced_ndim = selector->array_ndim;
    }

    int advanced_shape[MAX_TENSOR_DIMS];
    for (int axis = 0; axis < MAX_TENSOR_DIMS; axis++)
        advanced_shape[axis] = -1;
    for (int i = 0; i < plan->selector_count; i++)
    {
        TensorIndexSelector *selector = &plan->selectors[i];
        if (selector->kind != TN_INDEX_ARRAY)
            continue;
        for (int axis = 0; axis < selector->array_ndim; axis++)
        {
            int target_axis = plan->advanced_ndim - selector->array_ndim + axis;
            if (advanced_shape[target_axis] < 0)
                advanced_shape[target_axis] = selector->array_shape[axis];
            else if (selector->array_shape[axis] != advanced_shape[target_axis] &&
                     selector->array_shape[axis] != 1 &&
                     advanced_shape[target_axis] != 1)
                vm_error(vm, "Tensor index arrays could not be broadcast together.");
            else if (advanced_shape[target_axis] == 1)
                advanced_shape[target_axis] = selector->array_shape[axis];
        }
    }
    for (int axis = 0; axis < plan->advanced_ndim; axis++)
        plan->output_shape[axis] = advanced_shape[axis] < 0 ? 1 : advanced_shape[axis];
    plan->output_ndim = plan->advanced_ndim;
    for (int i = 0; i < plan->selector_count; i++)
    {
        TensorIndexSelector *selector = &plan->selectors[i];
        if (selector->kind == TN_INDEX_SLICE ||
            selector->kind == TN_INDEX_NEW_AXIS)
        {
            if (plan->output_ndim >= MAX_TENSOR_DIMS)
                vm_error(vm, "Indexed tensor has too many dimensions.");
            plan->output_shape[plan->output_ndim++] =
                selector->kind == TN_INDEX_SLICE ? selector->slice.count : 1;
        }
    }
}

static void _tensor_flatToCoordinates(int flat, int ndim, const int *shape,
                                      int *coordinates)
{
    for (int axis = ndim - 1; axis >= 0; axis--)
    {
        coordinates[axis] = flat % shape[axis];
        flat /= shape[axis];
    }
}

static void _tensor_indexCoordinates(TensorIndexPlan *plan,
                                     const int *output_coordinates,
                                     int *input_coordinates)
{
    int output_axis = plan->advanced_ndim;
    for (int i = 0; i < plan->selector_count; i++)
    {
        TensorIndexSelector *selector = &plan->selectors[i];
        switch (selector->kind)
        {
        case TN_INDEX_INT:
            input_coordinates[selector->input_axis] = selector->index;
            break;
        case TN_INDEX_SLICE:
            input_coordinates[selector->input_axis] =
                selector->slice.start + output_coordinates[output_axis++] * selector->slice.step;
            break;
        case TN_INDEX_NEW_AXIS:
            output_axis++;
            break;
        case TN_INDEX_ARRAY:
        {
            int offset = 0;
            int shift = plan->advanced_ndim - selector->array_ndim;
            for (int axis = 0; axis < selector->array_ndim; axis++)
            {
                int coordinate = selector->array_shape[axis] == 1
                                     ? 0
                                     : output_coordinates[shift + axis];
                offset = offset * selector->array_shape[axis] + coordinate;
            }
            input_coordinates[selector->input_axis] = selector->array_values[offset];
            break;
        }
        }
    }
}

Value tensor_getIndexed(VM *vm, PiTensor *tensor, int index_count,
                                Value *indices)
{
    TensorIndexPlan plan;
    _tensor_buildIndexPlan(vm, tensor, index_count, indices, &plan);
    if (plan.full_mask)
    {
        int shape[] = {plan.full_mask_count};
        PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(1, shape, tensor->type));
        for (int i = 0; i < plan.full_mask_count; i++)
            tensor_setFlat(result, i, tensor_getFlat(tensor, plan.full_mask_positions[i]));
        _tensor_freeIndexPlan(&plan);
        return NEW_OBJ(result);
    }

    if (!plan.advanced)
    {
        int shape[MAX_TENSOR_DIMS];
        int strides[MAX_TENSOR_DIMS];
        int output_axis = 0;
        int64_t offset = tensor->offset;
        for (int i = 0; i < plan.selector_count; i++)
        {
            TensorIndexSelector *selector = &plan.selectors[i];
            if (selector->kind == TN_INDEX_INT)
                offset += (int64_t)selector->index * tensor->strides[selector->input_axis];
            else if (selector->kind == TN_INDEX_SLICE)
            {
                offset += (int64_t)selector->slice.start * tensor->strides[selector->input_axis];
                shape[output_axis] = selector->slice.count;
                strides[output_axis++] = tensor->strides[selector->input_axis] * selector->slice.step;
            }
            else if (selector->kind == TN_INDEX_NEW_AXIS)
            {
                shape[output_axis] = 1;
                strides[output_axis++] = 0;
            }
        }
        PiTensor *result = (PiTensor *)add_obj(vm, new_tensorView(
            tensor, output_axis, shape, strides, offset));
        _tensor_freeIndexPlan(&plan);
        return NEW_OBJ(result);
    }

    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(
        plan.output_ndim, plan.output_shape, tensor->type));

    int output_coordinates[MAX_TENSOR_DIMS] = {0};
    int input_coordinates[MAX_TENSOR_DIMS]  = {0};

    for (int flat = 0; flat < result->size; flat++)
    {
        _tensor_flatToCoordinates(flat, result->ndim, result->shape, output_coordinates);
        _tensor_indexCoordinates(&plan, output_coordinates, input_coordinates);
        tensor_setFlat(result, flat, tensor_get(tensor, input_coordinates));
    }

    _tensor_freeIndexPlan(&plan);

    return NEW_OBJ(result);
}

static double _tensor_assignmentValue(VM *vm, Value value, int output_ndim,
                                      const int *output_shape,
                                      const int *output_coordinates)
{
    if (IS_NUM(value) || IS_BOOL(value))
        return IS_BOOL(value) ? (AS_BOOL(value) ? 1.0 : 0.0) : AS_NUM(value);
    if (IS_TENSOR(value))
    {
        PiTensor *source = AS_TENSOR(value);
        if (source->size == 1)
            return tensor_getFlat(source, 0);
        if (source->ndim > output_ndim)
            vm_error(vm, "Tensor assignment value cannot be broadcast to the indexed shape.");
        int shift = output_ndim - source->ndim;
        int coordinates[MAX_TENSOR_DIMS] = {0};
        for (int axis = 0; axis < source->ndim; axis++)
        {
            int target_axis = shift + axis;
            if (source->shape[axis] != 1 &&
                source->shape[axis] != output_shape[target_axis])
                vm_error(vm, "Tensor assignment value cannot be broadcast to the indexed shape.");
            coordinates[axis] = source->shape[axis] == 1
                                    ? 0
                                    : output_coordinates[target_axis];
        }
        return tensor_get(source, coordinates);
    }
    vm_error(vm, "Tensor assignment requires a number or tensor value.");
    return 0.0;
}

void tensor_setIndexed(VM *vm, PiTensor *tensor, int index_count,
                               Value *indices, Value value)
{
    TensorIndexPlan plan;
    _tensor_buildIndexPlan(vm, tensor, index_count, indices, &plan);
    if (plan.full_mask)
    {
        int shape[] = {plan.full_mask_count};
        int coordinates[MAX_TENSOR_DIMS] = {0};
        int output_coordinates[MAX_TENSOR_DIMS] = {0};
        for (int i = 0; i < plan.full_mask_count; i++)
        {
            int flat_index = plan.full_mask_positions[i];
            _tensor_flatToCoordinates(flat_index, tensor->ndim, tensor->shape, coordinates);
            output_coordinates[0] = i;
            tensor_set(tensor, coordinates, _tensor_assignmentValue(
                vm, value, 1, shape, output_coordinates));
        }
        _tensor_freeIndexPlan(&plan);
        return;
    }

    size_t output_count = 1;
    for (int axis = 0; axis < plan.output_ndim; axis++)
    {
        if (plan.output_shape[axis] != 0 &&
            output_count > (size_t)INT_MAX / (size_t)plan.output_shape[axis])
            vm_error(vm, "Indexed tensor result is too large.");
        output_count *= (size_t)plan.output_shape[axis];
    }
    int output_size = (int)output_count;
    if (IS_LIST(value))
    {
        PiList *list = AS_LIST(value);
        if (!list->is_numeric || plan.output_ndim != 1 ||
            list->items->size != output_size)
            vm_error(vm, "Tensor assignment list must match a one-dimensional indexed result.");
    }

    int output_coordinates[MAX_TENSOR_DIMS] = {0};
    int input_coordinates[MAX_TENSOR_DIMS]  = {0};

    for (int flat = 0; flat < output_size; flat++)
    {
        if (plan.output_ndim > 0)
            _tensor_flatToCoordinates(flat, plan.output_ndim, plan.output_shape,
                                      output_coordinates);
        _tensor_indexCoordinates(&plan, output_coordinates, input_coordinates);
        double assigned;
        if (IS_LIST(value))
            assigned = AS_NUM(LIST_AT(AS_LIST(value)->items, flat));
        else
            assigned = _tensor_assignmentValue(vm, value, plan.output_ndim,
                                               plan.output_shape, output_coordinates);
        tensor_set(tensor, input_coordinates, assigned);
    }
    _tensor_freeIndexPlan(&plan);
}
