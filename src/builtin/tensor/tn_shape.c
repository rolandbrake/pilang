#include "tn_shape.h"

#include <limits.h>
// #include <math.h/>
#include <stdlib.h>

#include "../pi_kwargs.h"
#include "tn_util.h"

static int _tn_axis(VM *vm, Value value, int ndim, bool allow_end)
{
    if (!IS_NUM(value) || !isfinite(AS_NUM(value)) ||
        floor(AS_NUM(value)) != AS_NUM(value) ||
        AS_NUM(value) < INT_MIN || AS_NUM(value) > INT_MAX)
        vm_error(vm, "tensor dimension must be an integer.");
    int axis = (int)AS_NUM(value);
    if (axis < 0)
        axis += ndim + (allow_end ? 1 : 0);
    if (axis < 0 || axis >= ndim + (allow_end ? 1 : 0))
        vm_error(vm, "tensor dimension is out of range.");
    return axis;
}

static bool _tn_isSequence(Value value)
{
    return IS_LIST(value) || IS_TUPLE(value);
}

static List *_tn_sequenceItems(Value value)
{
    return IS_LIST(value) ? AS_LIST(value)->items : AS_TUPLE(value)->items;
}

static void _tn_flatCoords(int flat, int ndim, const int *shape, int *coords)
{
    for (int d = ndim - 1; d >= 0; d--)
    {
        coords[d] = shape[d] == 0 ? 0 : flat % shape[d];
        if (shape[d] != 0)
            flat /= shape[d];
    }
}

Value tn_permute(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.permute expects a tensor and dimension order.");

    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "dims");
    Value dims_value;
    bool has_dims = _kw_get(kwargs, "dims", &dims_value);
    if (has_dims && argc != 1)
        vm_error(vm, "tensor.permute dimensions were provided more than once.");

    PiTensor *src = AS_TENSOR(argv[0]);
    int ndim = src->ndim;
    int *permutation = malloc(sizeof(int) * (size_t)ndim);
    int *shape = malloc(sizeof(int) * (size_t)ndim);
    int *strides = malloc(sizeof(int) * (size_t)ndim);
    if (ndim > 0 && (!permutation || !shape || !strides))
        vm_error(vm, "tensor.permute allocation failed.");

    List *items = NULL;
    if (has_dims)
    {
        if (!_tn_isSequence(dims_value))
            vm_error(vm, "tensor.permute dims must be a sequence.");
        items = _tn_sequenceItems(dims_value);
        if (items->size != ndim)
            vm_error(vm, "tensor.permute requires one dimension per tensor axis.");
    }
    else if (argc == 2 && _tn_isSequence(argv[1]))
    {
        items = _tn_sequenceItems(argv[1]);
        if (items->size != ndim)
            vm_error(vm, "tensor.permute requires one dimension per tensor axis.");
    }
    else if (argc != ndim + 1)
        vm_error(vm, "tensor.permute requires one dimension per tensor axis.");

    bool used[MAX_TENSOR_DIMS] = {FALSE};
    for (int i = 0; i < ndim; i++)
    {
        Value value = items ? *(Value *)_list_getAt(items, i) : argv[i + 1];
        int axis = _tn_axis(vm, value, ndim, FALSE);
        if (used[axis])
            vm_error(vm, "tensor.permute dimensions must be unique.");
        used[axis] = TRUE;
        permutation[i] = axis;
        shape[i] = src->shape[axis];
        strides[i] = src->strides[axis];
    }

    Object *view = new_tensorView(src, ndim, shape, strides, src->offset);
    free(permutation);
    free(shape);
    free(strides);
    return NEW_OBJ(add_obj(vm, view));
}

Value tn_stack(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2 || !_tn_isSequence(argv[0]))
        vm_error(vm, "tensor.stack expects a sequence of tensors and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "dim");

    Value dim_value;
    bool has_dim = _kw_get(kwargs, "dim", &dim_value);
    if (has_dim && argc > 1)
        vm_error(vm, "tensor.stack dim was provided more than once.");
    int count = _tn_sequenceItems(argv[0])->size;
    if (count == 0)
        vm_error(vm, "tensor.stack expects at least one tensor.");
    PiTensor *first = NULL;
    List *items = _tn_sequenceItems(argv[0]);
    for (int i = 0; i < count; i++)
    {
        Value item = *(Value *)_list_getAt(items, i);
        if (!IS_TENSOR(item))
            vm_error(vm, "tensor.stack sequence must contain tensors.");
        PiTensor *tensor = AS_TENSOR(item);
        if (!first)
            first = tensor;
        else
        {
            if (tensor->ndim != first->ndim || tensor->type != first->type)
                vm_error(vm, "tensor.stack tensors must have matching rank and dtype.");
            for (int d = 0; d < first->ndim; d++)
                if (tensor->shape[d] != first->shape[d])
                    vm_error(vm, "tensor.stack tensors must have matching shapes.");
        }
    }

    if (first->ndim >= MAX_TENSOR_DIMS)
        vm_error(vm, "tensor.stack result exceeds the maximum supported rank.");
    Value default_dim = NEW_NUM(0);
    int axis = _tn_axis(vm, has_dim ? dim_value : (argc > 1 ? argv[1] : default_dim),
                        first->ndim, TRUE);
    int shape[MAX_TENSOR_DIMS];
    for (int d = 0, out = 0; d < first->ndim + 1; d++)
        shape[d] = d == axis ? count : first->shape[out++];

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensor(first->ndim + 1, shape, first->type));
    int src_coords[MAX_TENSOR_DIMS];
    int out_coords[MAX_TENSOR_DIMS];
    for (int t = 0; t < count; t++)
    {
        PiTensor *source = AS_TENSOR(*(Value *)_list_getAt(items, t));
        for (int i = 0; i < source->size; i++)
        {
            _tn_flatCoords(i, source->ndim, source->shape, src_coords);
            for (int d = 0, in = 0; d < result->ndim; d++)
                out_coords[d] = d == axis ? t : src_coords[in++];
            tensor_set(result, out_coords, tensor_getFlat(source, i));
        }
    }
    return NEW_OBJ(result);
}

Value tn_split(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || argc > 3 || !IS_TENSOR(argv[0]) || !IS_NUM(argv[1]))
        vm_error(vm, "tensor.split expects a tensor, split size, and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "dim");
    if (argc > 2 && _kw_get(kwargs, "dim", &(Value){0}))
        vm_error(vm, "tensor.split dim was provided more than once.");

    PiTensor *src = AS_TENSOR(argv[0]);
    int split_size = (int)AS_NUM(argv[1]);
    if (split_size <= 0 || (double)split_size != AS_NUM(argv[1]))
        vm_error(vm, "tensor.split size must be a positive integer.");
    Value dim_value;
    bool has_dim = _kw_get(kwargs, "dim", &dim_value);
    int axis = _tn_axis(vm, has_dim ? dim_value : (argc > 2 ? argv[2] : NEW_NUM(0)),
                        src->ndim, FALSE);
    int axis_size = src->shape[axis];
    int count = (axis_size + split_size - 1) / split_size;
    List *results = list_create(sizeof(Value));
    if (!results)
        vm_error(vm, "tensor.split allocation failed.");

    int source_coords[MAX_TENSOR_DIMS];
    int target_coords[MAX_TENSOR_DIMS];
    for (int part = 0; part < count; part++)
    {
        int shape[MAX_TENSOR_DIMS];
        for (int d = 0; d < src->ndim; d++)
            shape[d] = src->shape[d];
        int start = part * split_size;
        int length = axis_size - start < split_size ? axis_size - start : split_size;
        shape[axis] = length;
        PiTensor *piece = (PiTensor *)add_obj(
            vm, new_tensorUninit(src->ndim, shape, src->type));
        for (int i = 0; i < piece->size; i++)
        {
            _tn_flatCoords(i, piece->ndim, piece->shape, target_coords);
            for (int d = 0; d < src->ndim; d++)
                source_coords[d] = target_coords[d] + (d == axis ? start : 0);
            tensor_setFlat(piece, i, tensor_get(src, source_coords));
        }
        Value result = NEW_OBJ(piece);
        _list_add(results, &result);
    }
    return NEW_OBJ(add_obj(vm, (Object *)new_tuple(results)));
}

Value tn_shape(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.shape expects a tensor and optional dim.");
    PiTensor *src = AS_TENSOR(argv[0]);
    if (argc == 2)
        return NEW_NUM(src->shape[_tn_axis(vm, argv[1], src->ndim, FALSE)]);
    Value values[MAX_TENSOR_DIMS];
    for (int d = 0; d < src->ndim; d++)
        values[d] = NEW_NUM(src->shape[d]);
    return _tnu_tuple(vm, "shape", src->ndim, values);
}

Value tn_ndim(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.ndim expects a tensor.");
    return NEW_NUM(AS_TENSOR(argv[0])->ndim);
}

Value tn_size(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.size expects a tensor.");
    return NEW_NUM(AS_TENSOR(argv[0])->size);
}

Value tn_isTensor(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "tensor.is_tensor expects one value.");
    return NEW_BOOL(IS_TENSOR(argv[0]));
}

Value tn_isScalar(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "tensor.is_scalar expects one value.");
    return NEW_BOOL(IS_TENSOR(argv[0]) && AS_TENSOR(argv[0])->ndim == 0);
}

Value tn_isVector(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "tensor.is_vector expects one value.");
    return NEW_BOOL(IS_TENSOR(argv[0]) && AS_TENSOR(argv[0])->ndim == 1);
}

Value tn_isMatrix(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "tensor.is_matrix expects one value.");
    return NEW_BOOL(IS_TENSOR(argv[0]) && AS_TENSOR(argv[0])->ndim == 2);
}

static Value _tn_scalarValue(PiTensor *tensor, double value)
{
    return tensor->type == TN_BOOL ? NEW_BOOL(value != 0.0) : NEW_NUM(value);
}

static Value _tn_listLevel(VM *vm, PiTensor *tensor, int dim, int *coords)
{
    List *items = list_create(sizeof(Value));
    if (!items)
        vm_error(vm, "tensor.tolist allocation failed.");
    for (int i = 0; i < tensor->shape[dim]; i++)
    {
        coords[dim] = i;
        Value value = dim == tensor->ndim - 1
                          ? _tn_scalarValue(tensor, tensor_get(tensor, coords))
                          : _tn_listLevel(vm, tensor, dim + 1, coords);
        _list_add(items, &value);
    }
    return NEW_OBJ(add_obj(vm, new_list(items)));
}

// item(t): the single value of a one-element tensor as a number (or bool).
Value tn_item(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.item expects a tensor.");
    PiTensor *tensor = AS_TENSOR(argv[0]);
    if (tensor->size != 1)
        vm_error(vm, "tensor.item requires a tensor with exactly one element.");
    return _tn_scalarValue(tensor, tensor_getFlat(tensor, 0));
}

// tolist(t): nested lists of numbers (bools for bool tensors), one level per
// dimension. A rank-0 tensor becomes a plain number or boolean.
Value tn_tolist(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.tolist expects a tensor.");
    PiTensor *tensor = AS_TENSOR(argv[0]);
    if (tensor->ndim == 0)
        return _tn_scalarValue(tensor, tensor_getFlat(tensor, 0));
    int coords[MAX_TENSOR_DIMS];
    return _tn_listLevel(vm, tensor, 0, coords);
}

static bool _tn_isContiguous(PiTensor *tensor)
{
    int expected = 1;
    for (int d = tensor->ndim - 1; d >= 0; d--)
    {
        if (tensor->shape[d] != 1 && tensor->strides[d] != expected)
            return FALSE;
        expected *= tensor->shape[d];
    }
    return TRUE;
}

static Value _tn_view(VM *vm, PiTensor *src, int ndim, int *shape, int *strides,
                      int offset)
{
    return NEW_OBJ(add_obj(vm, new_tensorView(src, ndim, shape, strides, offset)));
}

// A view when the data is laid out contiguously, otherwise a copy.
static Value _tn_reshapeTo(VM *vm, PiTensor *src, int ndim, int *shape)
{
    if (src->size == 0 || _tn_isContiguous(src))
    {
        int strides[MAX_TENSOR_DIMS];
        int step = 1;
        for (int d = ndim - 1; d >= 0; d--)
        {
            strides[d] = step;
            step *= shape[d] > 0 ? shape[d] : 1;
        }
        return _tn_view(vm, src, ndim, shape, strides, src->offset);
    }
    PiTensor *copy = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, src->type));
    for (int i = 0; i < src->size; i++)
        tensor_setFlat(copy, i, tensor_getFlat(src, i));
    return NEW_OBJ(copy);
}

static void _tn_noKeywords(VM *vm, const char *fname)
{
    _tnu_validateKeywords(vm, _kw_map(vm), fname, NULL, 0);
}

// reshape(t, 2, 3) / reshape(t, [2, 3]); one dimension may be -1.
Value tn_reshape(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.reshape expects a tensor and a shape.");
    _tn_noKeywords(vm, "reshape");
    PiTensor *src = AS_TENSOR(argv[0]);
    int shape[MAX_TENSOR_DIMS];
    int ndim = _tnu_shapeFromArgs(vm, "reshape", argc - 1, argv + 1, shape, TRUE);

    long long known = 1;
    int infer = -1;
    for (int d = 0; d < ndim; d++)
    {
        if (shape[d] == -1)
            infer = d;
        else
            known *= shape[d];
    }
    if (infer >= 0)
    {
        if (known == 0 || src->size % known != 0)
            vm_error(vm, "tensor.reshape cannot infer the dimension for this size.");
        shape[infer] = (int)(src->size / known);
        known *= shape[infer];
    }
    if (known != src->size)
        vm_error(vm, "tensor.reshape shape does not match the tensor size.");
    return _tn_reshapeTo(vm, src, ndim, shape);
}

Value tn_flatten(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.flatten expects a tensor.");
    _tn_noKeywords(vm, "flatten");
    PiTensor *src = AS_TENSOR(argv[0]);
    int shape[1] = {src->size};
    return _tn_reshapeTo(vm, src, 1, shape);
}

// tran(t) swaps the last two dimensions; tran(t, a, b) swaps a and b.
Value tn_tran(VM *vm, int argc, Value *argv)
{
    if ((argc != 1 && argc != 3) || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.tran expects a tensor and optionally two dimensions.");
    _tn_noKeywords(vm, "tran");
    PiTensor *src = AS_TENSOR(argv[0]);
    int shape[MAX_TENSOR_DIMS], strides[MAX_TENSOR_DIMS];
    for (int d = 0; d < src->ndim; d++)
    {
        shape[d] = src->shape[d];
        strides[d] = src->strides[d];
    }
    int a = src->ndim - 2, b = src->ndim - 1;
    if (argc == 3)
    {
        a = _tn_axis(vm, argv[1], src->ndim, FALSE);
        b = _tn_axis(vm, argv[2], src->ndim, FALSE);
    }
    if (src->ndim >= 2 || argc == 3)
    {
        int temp = shape[a];
        shape[a] = shape[b];
        shape[b] = temp;
        temp = strides[a];
        strides[a] = strides[b];
        strides[b] = temp;
    }
    return _tn_view(vm, src, src->ndim, shape, strides, src->offset);
}

// squeeze(t) drops every size-1 dimension; squeeze(t, dim) only that one.
Value tn_squeeze(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.squeeze expects a tensor and optional dim.");
    _tn_noKeywords(vm, "squeeze");
    PiTensor *src = AS_TENSOR(argv[0]);
    int only = argc == 2 ? _tn_axis(vm, argv[1], src->ndim, FALSE) : -1;
    int shape[MAX_TENSOR_DIMS], strides[MAX_TENSOR_DIMS];
    int ndim = 0;
    for (int d = 0; d < src->ndim; d++)
    {
        bool drop = src->shape[d] == 1 && (only < 0 || only == d);
        if (!drop)
        {
            shape[ndim] = src->shape[d];
            strides[ndim++] = src->strides[d];
        }
    }
    return _tn_view(vm, src, ndim, shape, strides, src->offset);
}

// expand_dims(t, dim) inserts a size-1 dimension at dim (negative counts from the end).
Value tn_expandDims(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.expand_dims expects a tensor and a dim.");
    _tn_noKeywords(vm, "expand_dims");
    PiTensor *src = AS_TENSOR(argv[0]);
    if (src->ndim >= MAX_TENSOR_DIMS)
        vm_error(vm, "tensor.expand_dims result exceeds the maximum supported rank.");
    int axis = _tn_axis(vm, argv[1], src->ndim, TRUE);
    int shape[MAX_TENSOR_DIMS], strides[MAX_TENSOR_DIMS];
    for (int d = 0, in = 0; d < src->ndim + 1; d++)
    {
        if (d == axis)
        {
            shape[d] = 1;
            strides[d] = axis < src->ndim ? src->strides[axis] * src->shape[axis] : 1;
        }
        else
        {
            shape[d] = src->shape[in];
            strides[d] = src->strides[in++];
        }
    }
    return _tn_view(vm, src, src->ndim + 1, shape, strides, src->offset);
}

// slice(t, start, stop) or slice(t, dim, start, stop): python-style range along
// one dimension (dim defaults to 0), returned as a view. start/stop may be nil
// and negative values count from the end. Keywords: start, stop, step, dim;
// step must be positive.
Value tn_slice(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"start", "stop", "step", "dim"};
    if (argc < 1 || argc > 4 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.slice expects a tensor, start, stop, and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "slice", allowed, 4);
    PiTensor *src = AS_TENSOR(argv[0]);
    if (src->ndim < 1)
        vm_error(vm, "tensor.slice expects a tensor with at least one dimension.");

    bool with_dim = argc == 4;
    Value start_value = NEW_NIL(), stop_value = NEW_NIL(),
          step_value = NEW_NIL(), dim_value = NEW_NIL();
    _tnu_arg(vm, "slice", kwargs, argc, argv, with_dim ? 2 : 1, "start", &start_value);
    _tnu_arg(vm, "slice", kwargs, argc, argv, with_dim ? 3 : 2, "stop", &stop_value);
    _tnu_arg(vm, "slice", kwargs, argc, argv, with_dim ? 1 : -1, "dim", &dim_value);
    _tnu_arg(vm, "slice", kwargs, argc, argv, -1, "step", &step_value);

    int axis = IS_NIL(dim_value) ? 0 : _tnu_axis(vm, "slice", dim_value, src->ndim, FALSE);
    int step = IS_NIL(step_value) ? 1 : _tnu_int(vm, "slice", "step", step_value);
    if (step <= 0)
        vm_error(vm, "tensor.slice step must be positive.");

    int n = src->shape[axis];
    int start = 0, stop = n;
    if (!IS_NIL(start_value))
    {
        start = _tnu_int(vm, "slice", "start", start_value);
        if (start < 0)
            start += n;
        start = start < 0 ? 0 : (start > n ? n : start);
    }
    if (!IS_NIL(stop_value))
    {
        stop = _tnu_int(vm, "slice", "stop", stop_value);
        if (stop < 0)
            stop += n;
        stop = stop < 0 ? 0 : (stop > n ? n : stop);
    }
    int length = stop > start ? (int)(((long long)stop - start + step - 1) / step) : 0;

    int shape[MAX_TENSOR_DIMS], strides[MAX_TENSOR_DIMS];
    for (int d = 0; d < src->ndim; d++)
    {
        shape[d] = src->shape[d];
        strides[d] = src->strides[d];
    }
    int offset = src->offset + (length > 0 ? start * src->strides[axis] : 0);
    shape[axis] = length;
    strides[axis] = src->strides[axis] * step;
    return _tn_view(vm, src, src->ndim, shape, strides, offset);
}

static Value _tn_concatItem(bool pair, Value *argv, List *items, int i)
{
    return pair ? argv[i] : *(Value *)_list_getAt(items, i);
}

// concat(a, b, dim) joins two tensors; concat([a, b, c], dim) joins a sequence.
// dim defaults to 0.
Value tn_concat(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"dim"};
    bool pair = argc >= 1 && IS_TENSOR(argv[0]);
    if (argc < 1 || argc > 3 || (!pair && !_tn_isSequence(argv[0])) ||
        (pair && (argc < 2 || !IS_TENSOR(argv[1]))) || (!pair && argc > 2))
        vm_error(vm, "tensor.concat expects two tensors, or a sequence of tensors, and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "concat", allowed, 1);
    Value dim_value = NEW_NUM(0);
    _tnu_arg(vm, "concat", kwargs, argc, argv, pair ? 2 : 1, "dim", &dim_value);

    List *items = pair ? NULL : _tn_sequenceItems(argv[0]);
    int count = pair ? 2 : items->size;
    if (count == 0)
        vm_error(vm, "tensor.concat expects at least one tensor.");
    PiTensor *first = NULL;
    for (int i = 0; i < count; i++)
    {
        Value item = _tn_concatItem(pair, argv, items, i);
        if (!IS_TENSOR(item))
            vm_error(vm, "tensor.concat sequence must contain tensors.");
        if (!first)
        {
            first = AS_TENSOR(item);
            if (first->ndim < 1)
                vm_error(vm, "tensor.concat tensors must have at least one dimension.");
        }
        else if (AS_TENSOR(item)->ndim != first->ndim ||
                 AS_TENSOR(item)->type != first->type)
            vm_error(vm, "tensor.concat tensors must have matching rank and dtype.");
    }
    int axis = _tn_axis(vm, dim_value, first->ndim, FALSE);

    int shape[MAX_TENSOR_DIMS];
    for (int d = 0; d < first->ndim; d++)
        shape[d] = first->shape[d];
    shape[axis] = 0;
    for (int i = 0; i < count; i++)
    {
        PiTensor *tensor = AS_TENSOR(_tn_concatItem(pair, argv, items, i));
        for (int d = 0; d < first->ndim; d++)
            if (d != axis && tensor->shape[d] != first->shape[d])
                vm_error(vm, "tensor.concat shapes must match except along dim.");
        shape[axis] += tensor->shape[axis];
    }

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(first->ndim, shape, first->type));
    int coords[MAX_TENSOR_DIMS];
    int base = 0;
    for (int i = 0; i < count; i++)
    {
        PiTensor *source = AS_TENSOR(_tn_concatItem(pair, argv, items, i));
        for (int k = 0; k < source->size; k++)
        {
            _tn_flatCoords(k, source->ndim, source->shape, coords);
            double value = tensor_getFlat(source, k);
            coords[axis] += base;
            tensor_set(result, coords, value);
        }
        base += source->shape[axis];
    }
    return NEW_OBJ(result);
}
