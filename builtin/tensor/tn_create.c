#include "pi_tensor.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../pi_kwargs.h"
#include "../../src/common.h"

static void _tn_validateKeywords(VM *vm, PiMap *kwargs,
                                 const char *const *allowed, int allowed_count)
{
    if (!kwargs)
        return;

    HT_Iterator it = _ht_iterator(kwargs->table);
    while (_ht_next(&it))
    {
        bool found = FALSE;
        for (int i = 0; i < allowed_count; i++)
            if (strcmp(it.key, allowed[i]) == 0)
            {
                found = TRUE;
                break;
            }
        if (!found)
            vm_errorf(vm, "Unexpected tensor keyword argument '%s'.", it.key);
    }
}

static bool _tn_isSequence(Value value)
{
    return IS_LIST(value) || IS_TUPLE(value);
}

static List *_tn_sequenceItems(Value value)
{
    return IS_LIST(value) ? AS_LIST(value)->items : AS_TUPLE(value)->items;
}

static int _tn_dimension(VM *vm, Value value)
{
    if (!IS_NUM(value) || !isfinite(AS_NUM(value)) || AS_NUM(value) < 0 ||
        floor(AS_NUM(value)) != AS_NUM(value) || AS_NUM(value) > INT_MAX)
        vm_error(vm, "tensor dimensions must be non-negative integer numbers.");
    return (int)AS_NUM(value);
}

static int _tn_shapeFromValue(VM *vm, Value value, int **out_shape)
{
    int ndim;
    List *items = NULL;
    if (_tn_isSequence(value))
    {
        items = _tn_sequenceItems(value);
        ndim = items->size;
    }
    else
        ndim = 1;

    if (ndim > MAX_TENSOR_DIMS)
        vm_error(vm, "tensor rank exceeds the maximum supported dimensions.");

    int *shape = ndim > 0 ? malloc(sizeof(int) * (size_t)ndim) : NULL;
    if (ndim > 0 && !shape)
        vm_error(vm, "tensor shape allocation failed.");

    for (int i = 0; i < ndim; i++)
    {
        Value dimension = items ? *(Value *)_list_getAt(items, i) : value;
        shape[i] = _tn_dimension(vm, dimension);
    }
    *out_shape = shape;
    return ndim;
}

static int _tn_shapeFromArgs(VM *vm, int argc, Value *argv, int **out_shape)
{
    if (argc == 1 && _tn_isSequence(argv[0]))
        return _tn_shapeFromValue(vm, argv[0], out_shape);
    if (argc <= 0 || argc > MAX_TENSOR_DIMS)
        vm_error(vm, "expected a tensor shape with one or more dimensions.");

    int *shape = malloc(sizeof(int) * (size_t)argc);
    if (!shape)
        vm_error(vm, "tensor shape allocation failed.");
    for (int i = 0; i < argc; i++)
        shape[i] = _tn_dimension(vm, argv[i]);
    *out_shape = shape;
    return argc;
}

static TensorType _tn_dtypeKeyword(VM *vm, PiMap *kwargs, TensorType default_type)
{
    Value value;
    if (!_kw_get(kwargs, "dtype", &value) || IS_NIL(value))
        return default_type;
    return tn_dtypeFromValue(vm, value);
}

static PiTensor *_tn_newFilled(VM *vm, int ndim, int *shape,
                               TensorType dtype, double fill)
{
    Object *object = fill == 0.0
                         ? new_tensor(ndim, shape, dtype)
                         : new_tensorUninit(ndim, shape, dtype);
    PiTensor *tensor = (PiTensor *)add_obj(vm, object);
    if (fill != 0.0)
        for (int i = 0; i < tensor->size; i++)
            tensor_setFlat(tensor, i, fill);
    return tensor;
}

static bool _tn_inferShape(Value value, int depth, int *shape, int *ndim)
{
    if (IS_NUM(value) || IS_BOOL(value))
    {
        if (*ndim < 0)
            *ndim = depth;
        return *ndim == depth;
    }
    if (!_tn_isSequence(value) || depth >= MAX_TENSOR_DIMS)
        return FALSE;

    List *items = _tn_sequenceItems(value);
    if (*ndim >= 0 && depth >= *ndim)
        return FALSE;
    if (shape[depth] < 0)
        shape[depth] = items->size;
    else if (shape[depth] != items->size)
        return FALSE;

    if (items->size == 0)
    {
        if (*ndim < 0)
            *ndim = depth + 1;
        return *ndim == depth + 1;
    }
    for (int i = 0; i < items->size; i++)
        if (!_tn_inferShape(*(Value *)_list_getAt(items, i), depth + 1,
                            shape, ndim))
            return FALSE;
    return TRUE;
}

static void _tn_copyValues(Value value, PiTensor *tensor, int *cursor)
{
    if (IS_NUM(value) || IS_BOOL(value))
    {
        tensor_setFlat(tensor, (*cursor)++,
                       IS_BOOL(value) ? (AS_BOOL(value) ? 1.0 : 0.0)
                                      : AS_NUM(value));
        return;
    }

    List *items = _tn_sequenceItems(value);
    for (int i = 0; i < items->size; i++)
        _tn_copyValues(*(Value *)_list_getAt(items, i), tensor, cursor);
}

Value tn_zeros(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"size", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 2);

    Value size;
    bool has_size = _kw_get(kwargs, "size", &size);
    if (has_size && argc > 0)
        vm_error(vm, "tensor.zeros size was provided more than once.");
    if (has_size && !IS_NIL(size))
    {
        int *shape = NULL;
        int ndim = _tn_shapeFromValue(vm, size, &shape);
        PiTensor *tensor = _tn_newFilled(vm, ndim, shape,
                                         _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                         0.0);
        free(shape);
        return NEW_OBJ(tensor);
    }
    if (has_size)
        vm_error(vm, "tensor.zeros size must be a shape.");

    int *shape = NULL;
    int ndim = _tn_shapeFromArgs(vm, argc, argv, &shape);
    PiTensor *tensor = _tn_newFilled(vm, ndim, shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     0.0);
    free(shape);
    return NEW_OBJ(tensor);
}

Value tn_ones(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"size", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 2);

    Value size;
    bool has_size = _kw_get(kwargs, "size", &size);
    if (has_size && argc > 0)
        vm_error(vm, "tensor.ones size was provided more than once.");
    int *shape = NULL;
    int ndim;
    if (has_size && !IS_NIL(size))
        ndim = _tn_shapeFromValue(vm, size, &shape);
    else if (has_size)
        vm_error(vm, "tensor.ones size must be a shape.");
    else
        ndim = _tn_shapeFromArgs(vm, argc, argv, &shape);

    PiTensor *tensor = _tn_newFilled(vm, ndim, shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     1.0);
    free(shape);
    return NEW_OBJ(tensor);
}

Value tn_eye(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"n", "m", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 3);
    if (argc > 2)
        vm_error(vm, "tensor.eye expects n and optional m.");

    Value n_value, m_value;
    bool has_n = _kw_get(kwargs, "n", &n_value);
    bool has_m = _kw_get(kwargs, "m", &m_value);
    if ((argc > 0 && has_n) || (argc > 1 && has_m))
        vm_error(vm, "tensor.eye argument was provided more than once.");
    if (argc > 0)
        n_value = argv[0];
    if (argc > 1)
        m_value = argv[1];
    if (argc == 0 && !has_n)
        vm_error(vm, "tensor.eye requires n.");

    int n = _tn_dimension(vm, n_value);
    int m = has_m ? _tn_dimension(vm, m_value) : n;
    int shape[2] = {n, m};
    PiTensor *tensor = _tn_newFilled(vm, 2, shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     0.0);
    for (int i = 0; i < (n < m ? n : m); i++)
        tensor_set(tensor, (int[]){i, i}, 1.0);
    return NEW_OBJ(tensor);
}

Value tn_full(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"size", "fill_value", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 3);
    if (argc > 2)
        vm_error(vm, "tensor.full expects size and fill_value.");

    Value size, fill_value;
    bool has_size = _kw_get(kwargs, "size", &size);
    bool has_fill = _kw_get(kwargs, "fill_value", &fill_value);
    if ((argc > 0 && has_size) || (argc > 1 && has_fill))
        vm_error(vm, "tensor.full argument was provided more than once.");
    if (argc > 0)
        size = argv[0];
    if (argc > 1)
        fill_value = argv[1];
    if (!(argc > 0 || has_size) || !(argc > 1 || has_fill))
        vm_error(vm, "tensor.full requires size and fill_value.");
    if (!IS_NUM(fill_value) && !IS_BOOL(fill_value))
        vm_error(vm, "tensor.full fill_value must be numeric or boolean.");

    int *shape = NULL;
    int ndim = _tn_shapeFromValue(vm, size, &shape);
    double fill = IS_BOOL(fill_value)
                      ? (AS_BOOL(fill_value) ? 1.0 : 0.0)
                      : AS_NUM(fill_value);
    PiTensor *tensor = _tn_newFilled(vm, ndim, shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     fill);
    free(shape);
    return NEW_OBJ(tensor);
}

Value tn_arange(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"start", "end", "step", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 4);
    if (argc > 3)
        vm_error(vm, "tensor.arange expects end, or start, end, and optional step.");

    Value start_value, end_value, step_value;
    bool has_start = _kw_get(kwargs, "start", &start_value);
    bool has_end = _kw_get(kwargs, "end", &end_value);
    bool has_step = _kw_get(kwargs, "step", &step_value);

    if (argc == 1 && !has_start && !has_end)
    {
        end_value = argv[0];
        has_end = TRUE;
    }
    else
    {
        if ((argc > 0 && has_start) || (argc > 1 && has_end) ||
            (argc > 2 && has_step))
            vm_error(vm, "tensor.arange argument was provided more than once.");
        if (argc > 0)
        {
            start_value = argv[0];
            has_start = TRUE;
        }
        if (argc > 1)
        {
            end_value = argv[1];
            has_end = TRUE;
        }
        if (argc > 2)
        {
            step_value = argv[2];
            has_step = TRUE;
        }
    }

    if (!has_end)
        vm_error(vm, "tensor.arange requires end.");
    double start = has_start ? (IS_NUM(start_value) ? AS_NUM(start_value) : NAN) : 0.0;
    double end = IS_NUM(end_value) ? AS_NUM(end_value) : NAN;
    double step = has_step ? (IS_NUM(step_value) ? AS_NUM(step_value) : NAN) : 1.0;
    if (!isfinite(start) || !isfinite(end) || !isfinite(step) || step == 0.0)
        vm_error(vm, "tensor.arange arguments must be finite numbers and step cannot be zero.");

    double distance = step > 0.0 ? end - start : start - end;
    int count = 0;
    if (distance > 0.0)
    {
        double count_value = ceil(distance / fabs(step));
        if (!isfinite(count_value) || count_value > INT_MAX)
            vm_error(vm, "tensor.arange result is too large.");
        count = (int)count_value;
    }

    int shape = count;
    PiTensor *tensor = _tn_newFilled(vm, 1, &shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     0.0);
    for (int i = 0; i < count; i++)
        tensor_setFlat(tensor, i, start + i * step);
    return NEW_OBJ(tensor);
}

Value tn_linspace(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"start", "end", "steps", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 4);
    if (argc > 3)
        vm_error(vm, "tensor.linspace expects start, end, and optional steps.");

    Value start_value, end_value, steps_value;
    bool has_start = _kw_get(kwargs, "start", &start_value);
    bool has_end = _kw_get(kwargs, "end", &end_value);
    bool has_steps = _kw_get(kwargs, "steps", &steps_value);
    if ((argc > 0 && has_start) || (argc > 1 && has_end) ||
        (argc > 2 && has_steps))
        vm_error(vm, "tensor.linspace argument was provided more than once.");
    if (argc > 0)
    {
        start_value = argv[0];
        has_start = TRUE;
    }
    if (argc > 1)
    {
        end_value = argv[1];
        has_end = TRUE;
    }
    if (argc > 2)
    {
        steps_value = argv[2];
        has_steps = TRUE;
    }
    if (!has_start || !has_end || !IS_NUM(start_value) || !IS_NUM(end_value))
        vm_error(vm, "tensor.linspace requires numeric start and end values.");

    double steps_number = has_steps
                              ? (IS_NUM(steps_value) ? AS_NUM(steps_value) : NAN)
                              : 50.0;
    if (!isfinite(steps_number) || steps_number < 0 ||
        floor(steps_number) != steps_number || steps_number > INT_MAX)
        vm_error(vm, "tensor.linspace steps must be a non-negative integer.");

    int count = (int)steps_number;
    int shape = count;
    PiTensor *tensor = _tn_newFilled(vm, 1, &shape,
                                     _tn_dtypeKeyword(vm, kwargs, TN_FLOAT64),
                                     0.0);
    double start = AS_NUM(start_value);
    double end = AS_NUM(end_value);
    if (count == 1)
        tensor_setFlat(tensor, 0, start);
    else if (count > 1)
    {
        double step = (end - start) / (count - 1);
        for (int i = 0; i < count; i++)
            tensor_setFlat(tensor, i, start + i * step);
        tensor_setFlat(tensor, count - 1, end);
    }
    return NEW_OBJ(tensor);
}

Value tn_tensor(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"data", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 2);
    if (argc > 1)
        vm_error(vm, "tensor.tensor expects one data argument.");

    Value data;
    bool has_data = _kw_get(kwargs, "data", &data);
    if (argc > 0 && has_data)
        vm_error(vm, "tensor.tensor data was provided more than once.");
    if (argc > 0)
        data = argv[0];
    else if (!has_data)
        vm_error(vm, "tensor.tensor requires data.");

    Value dtype_value;
    bool has_dtype = _kw_get(kwargs, "dtype", &dtype_value) && !IS_NIL(dtype_value);
    TensorType dtype = has_dtype
                           ? tn_dtypeFromValue(vm, dtype_value)
                           : (IS_TENSOR(data) ? AS_TENSOR(data)->type : TN_FLOAT64);

    if (IS_TENSOR(data))
    {
        PiTensor *source = AS_TENSOR(data);
        if (dtype == source->type)
            return NEW_OBJ(add_obj(vm, tensor_copy(source)));
        PiTensor *copy = (PiTensor *)add_obj(
            vm, new_tensorUninit(source->ndim, source->shape, dtype));
        for (int i = 0; i < source->size; i++)
            tensor_setFlat(copy, i, tensor_getFlat(source, i));
        return NEW_OBJ(copy);
    }

    int shape[MAX_TENSOR_DIMS];
    for (int i = 0; i < MAX_TENSOR_DIMS; i++)
        shape[i] = -1;
    int ndim = -1;
    if (!_tn_inferShape(data, 0, shape, &ndim) || ndim < 0)
        vm_error(vm, "tensor.tensor expects rectangular numeric or boolean data.");

    PiTensor *tensor = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, dtype));
    int cursor = 0;
    _tn_copyValues(data, tensor, &cursor);
    return NEW_OBJ(tensor);
}
