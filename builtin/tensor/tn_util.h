#ifndef PILANG_TENSOR_TN_UTIL_H
#define PILANG_TENSOR_TN_UTIL_H

// Internal helpers shared by the tn_*.c files.
// Header-only (static inline), so nothing new has to be added to the build.

#include "pi_tensor.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../pi_kwargs.h"
#include "../../src/pi_vm.h"

static inline void _tnu_validateKeywords(VM *vm, PiMap *kwargs, const char *fname,
                                         const char *const *allowed, int count)
{
    if (!kwargs)
        return;
    HT_Iterator it = _ht_iterator(kwargs->table);
    while (_ht_next(&it))
    {
        bool known = FALSE;
        for (int i = 0; i < count; i++)
            if (strcmp(it.key, allowed[i]) == 0)
            {
                known = TRUE;
                break;
            }
        if (!known)
            vm_errorf(vm, "tensor.%s got an unexpected keyword argument '%s'.",
                      fname, it.key);
    }
}

// Reads an argument that may be given positionally (argv[index], pass a
// negative index for keyword-only) or by keyword. Returns whether it was given.
static inline bool _tnu_arg(VM *vm, const char *fname, PiMap *kwargs, int argc,
                            Value *argv, int index, const char *name, Value *out)
{
    bool has = index >= 0 && index < argc;
    if (has)
        *out = argv[index];
    Value keyword;
    if (_kw_get(kwargs, name, &keyword))
    {
        if (has)
            vm_errorf(vm, "tensor.%s argument '%s' was provided more than once.",
                      fname, name);
        *out = keyword;
        has = TRUE;
    }
    return has;
}

static inline int _tnu_int(VM *vm, const char *fname, const char *what, Value value)
{
    if (!IS_NUM(value) || !isfinite(AS_NUM(value)) ||
        floor(AS_NUM(value)) != AS_NUM(value) ||
        AS_NUM(value) < INT_MIN || AS_NUM(value) > INT_MAX)
        vm_errorf(vm, "tensor.%s %s must be an integer.", fname, what);
    return (int)AS_NUM(value);
}

static inline int _tnu_axis(VM *vm, const char *fname, Value value, int ndim,
                            bool allow_end)
{
    int limit = ndim + (allow_end ? 1 : 0);
    int axis = _tnu_int(vm, fname, "dim", value);
    if (axis < 0)
        axis += limit;
    if (axis < 0 || axis >= limit)
        vm_errorf(vm, "tensor.%s dim is out of range.", fname);
    return axis;
}

// Delta degrees of freedom for variance-style functions: 1 (sample estimator)
// unless the caller passes ddof=0 (population estimator) or another value.
static inline int _tnu_ddof(VM *vm, const char *fname, PiMap *kwargs)
{
    Value value;
    if (!_kw_get(kwargs, "ddof", &value))
        return 1;
    int ddof = _tnu_int(vm, fname, "ddof", value);
    if (ddof < 0)
        vm_errorf(vm, "tensor.%s ddof must not be negative.", fname);
    return ddof;
}

static inline bool _tnu_isSequence(Value value)
{
    return IS_LIST(value) || IS_TUPLE(value);
}

static inline List *_tnu_sequenceItems(Value value)
{
    return IS_LIST(value) ? AS_LIST(value)->items : AS_TUPLE(value)->items;
}

static inline int _tnu_dimension(VM *vm, const char *fname, Value value,
                                 bool allow_infer, int *inferred)
{
    int n = _tnu_int(vm, fname, "shape dimension", value);
    if (n == -1 && allow_infer)
    {
        if (++(*inferred) > 1)
            vm_errorf(vm, "tensor.%s can infer at most one dimension.", fname);
    }
    else if (n < 0)
        vm_errorf(vm, "tensor.%s shape dimensions must be non-negative.", fname);
    return n;
}

// Shape from a single number or a list/tuple of numbers. `shape` must hold
// MAX_TENSOR_DIMS ints. With allow_infer one dimension may be -1.
static inline int _tnu_shapeFromValue(VM *vm, const char *fname, Value value,
                                      int *shape, bool allow_infer)
{
    List *items = _tnu_isSequence(value) ? _tnu_sequenceItems(value) : NULL;
    int ndim = items ? items->size : 1;
    if (ndim > MAX_TENSOR_DIMS)
        vm_errorf(vm, "tensor.%s rank exceeds the maximum supported dimensions.", fname);
    int inferred = 0;
    for (int i = 0; i < ndim; i++)
        shape[i] = _tnu_dimension(vm, fname,
                                  items ? *(Value *)_list_getAt(items, i) : value,
                                  allow_infer, &inferred);
    return ndim;
}

// Shape given either as one sequence/number or as several numbers.
static inline int _tnu_shapeFromArgs(VM *vm, const char *fname, int argc,
                                     Value *argv, int *shape, bool allow_infer)
{
    if (argc == 1)
        return _tnu_shapeFromValue(vm, fname, argv[0], shape, allow_infer);
    if (argc <= 0 || argc > MAX_TENSOR_DIMS)
        vm_errorf(vm, "tensor.%s expects a shape with one or more dimensions.", fname);
    int inferred = 0;
    for (int i = 0; i < argc; i++)
        shape[i] = _tnu_dimension(vm, fname, argv[i], allow_infer, &inferred);
    return argc;
}

static inline Value _tnu_tuple(VM *vm, const char *fname, int count, Value *values)
{
    List *items = list_create(sizeof(Value));
    if (!items)
        vm_errorf(vm, "tensor.%s tuple allocation failed.", fname);
    for (int i = 0; i < count; i++)
        _list_add(items, &values[i]);
    return NEW_OBJ(add_obj(vm, (Object *)new_tuple(items)));
}


static inline TensorType _tnu_dtype(VM *vm, PiMap *kwargs, TensorType fallback)
{
    Value value;
    if (!_kw_get(kwargs, "dtype", &value) || IS_NIL(value))
        return fallback;
    return tn_dtypeFromValue(vm, value);
}

static inline bool _tnu_isFloatType(TensorType type)
{
    return type == TN_FLOAT32 || type == TN_FLOAT64;
}

// float types stay as they are, everything else becomes float64
static inline TensorType _tnu_floatType(TensorType type)
{
    return _tnu_isFloatType(type) ? type : TN_FLOAT64;
}

// float types stay as they are, bool/int types accumulate as int64
static inline TensorType _tnu_sumType(TensorType type)
{
    return _tnu_isFloatType(type) ? type : TN_INT64;
}

// Creates a rank-0 tensor rather than exposing a computed scalar as a VM value.
static inline Value _tnu_scalar(VM *vm, TensorType type, double value)
{
    PiTensor *tensor = (PiTensor *)add_obj(vm, new_tensorUninit(0, NULL, type));
    tensor_setFlat(tensor, 0, value);
    return NEW_OBJ(tensor);
}


// Uniform double in [0, 1). Several rand() calls are combined because
// RAND_MAX can be as small as 32767.
static inline double _tnu_uniform(void)
{
    const double base = (double)RAND_MAX + 1.0;
    double value = 0.0;
    for (int i = 0; i < 3; i++)
        value = (value + (double)rand()) / base;
    if (value >= 1.0)
        value = 1.0 - DBL_EPSILON / 2.0;
    return value;
}

// Uniform integer in [0, n).
static inline int _tnu_below(int n)
{
    int k = (int)(_tnu_uniform() * n);
    return k >= n ? n - 1 : k;
}


static inline int _tnu_compareDouble(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

typedef struct
{
    bool full;    // reduce over every element
    int dim;      // axis when !full
    bool keepdim; // keep the reduced axis with size 1
} TnAxisSpec;

// Parses `dim` and `keepdim`, which sit at argv[first] and argv[first + 1]
// (or are passed by keyword). dim == nil means "reduce over everything".
static inline TnAxisSpec _tnu_axisSpec(VM *vm, const char *fname, PiTensor *src,
                                       PiMap *kwargs, int argc, Value *argv,
                                       int first)
{
    if (argc > first + 2)
        vm_errorf(vm, "tensor.%s received too many arguments.", fname);
    TnAxisSpec spec = {TRUE, 0, FALSE};
    Value dim_value, keep_value;
    if (_tnu_arg(vm, fname, kwargs, argc, argv, first, "dim", &dim_value) &&
        !IS_NIL(dim_value))
    {
        spec.full = FALSE;
        spec.dim = _tnu_axis(vm, fname, dim_value, src->ndim, FALSE);
    }
    if (_tnu_arg(vm, fname, kwargs, argc, argv, first + 1, "keepdim", &keep_value))
    {
        if (!IS_BOOL(keep_value))
            vm_errorf(vm, "tensor.%s keepdim must be a boolean.", fname);
        spec.keepdim = AS_BOOL(keep_value);
    }
    return spec;
}

typedef double (*TnAxisFn)(double *values, int count, void *context);

// Gathers every lane along the chosen axis into a scratch buffer and calls fn
// on it. The buffer may be modified (sorted) by fn. Always returns a tensor;
// a reduction with no remaining dimensions produces a rank-0 tensor.
static inline Value _tnu_reduceAxis(VM *vm, const char *fname, PiTensor *src,
                                    TnAxisSpec spec, TensorType out_type,
                                    bool boolean_out, int min_len, TnAxisFn fn,
                                    void *context)
{
    int outer = 1, inner = 1, axis_size;
    int out_shape[MAX_TENSOR_DIMS];
    int out_ndim = 0;
    if (spec.full)
    {
        axis_size = src->size;
        if (spec.keepdim)
            for (; out_ndim < src->ndim; out_ndim++)
                out_shape[out_ndim] = 1;
    }
    else
    {
        axis_size = src->shape[spec.dim];
        for (int d = 0; d < spec.dim; d++)
            outer *= src->shape[d];
        for (int d = spec.dim + 1; d < src->ndim; d++)
            inner *= src->shape[d];
        for (int d = 0; d < src->ndim; d++)
        {
            if (d != spec.dim)
                out_shape[out_ndim++] = src->shape[d];
            else if (spec.keepdim)
                out_shape[out_ndim++] = 1;
        }
    }
    if (axis_size < min_len)
        vm_errorf(vm, "tensor.%s cannot reduce over an empty axis.", fname);

    double *values = malloc(sizeof(double) * (size_t)(axis_size > 0 ? axis_size : 1));
    if (!values)
        vm_errorf(vm, "tensor.%s allocation failed.", fname);

    if (out_ndim == 0)
    {
        for (int a = 0; a < axis_size; a++)
            values[a] = tensor_getFlat(src, a);
        double r = fn(values, axis_size, context);
        free(values);
        return _tnu_scalar(vm, out_type, r);
    }

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(out_ndim, out_shape, out_type));
    for (int o = 0; o < outer; o++)
        for (int in = 0; in < inner; in++)
        {
            for (int a = 0; a < axis_size; a++)
                values[a] = tensor_getFlat(src, (o * axis_size + a) * inner + in);
            tensor_setFlat(result, o * inner + in, fn(values, axis_size, context));
        }
    free(values);
    return NEW_OBJ(result);
}

#endif
