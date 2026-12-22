#include "tn_random.h"

#include <math.h>
#include <limits.h>
#include <stdlib.h>

#include "../../src/pi_vm.h"
#include "tn_util.h"

Value tn_seed(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_NUM(argv[0]) || !isfinite(AS_NUM(argv[0])) ||
        floor(AS_NUM(argv[0])) != AS_NUM(argv[0]))
        vm_error(vm, "tensor.random.seed expects an integer.");
    srand((unsigned int)AS_NUM(argv[0]));
    return NEW_NIL();
}

Value tn_permutation(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "tensor.random.permutation expects a tensor or non-negative integer.");
    PiTensor *result;
    if (IS_TENSOR(argv[0]))
    {
        PiTensor *source = AS_TENSOR(argv[0]);
        result = (PiTensor *)add_obj(vm, tensor_copy(source));
    }
    else if (IS_NUM(argv[0]) && isfinite(AS_NUM(argv[0])) &&
             AS_NUM(argv[0]) >= 0 && floor(AS_NUM(argv[0])) == AS_NUM(argv[0]) &&
             AS_NUM(argv[0]) <= INT_MAX)
    {
        int length = (int)AS_NUM(argv[0]);
        result = (PiTensor *)add_obj(vm, new_tensorUninit(1, &length, TN_INT64));
        for (int i = 0; i < length; i++)
            tensor_setFlat(result, i, i);
    }
    else
        vm_error(vm, "tensor.random.permutation expects a tensor or non-negative integer.");

    for (int i = result->size - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        double value = tensor_getFlat(result, i);
        tensor_setFlat(result, i, tensor_getFlat(result, j));
        tensor_setFlat(result, j, value);
    }
    return NEW_OBJ(result);
}

Value tn_choice(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.random.choice expects a non-empty vector.");
    PiTensor *tensor = AS_TENSOR(argv[0]);
    if (tensor->ndim != 1 || tensor->size == 0)
        vm_error(vm, "tensor.random.choice expects a non-empty vector.");
    return _tnu_scalar(vm, tensor->type,
                       tensor_getFlat(tensor, _tnu_below(tensor->size)));
}

// Shape from positional dims / one sequence, or from the size= keyword.
static int _tn_randShape(VM *vm, const char *fname, PiMap *kwargs, int argc,
                         Value *argv, int *shape)
{
    Value size;
    bool has_size = _kw_get(kwargs, "size", &size);
    if (has_size && argc > 0)
        vm_errorf(vm, "tensor.%s size was provided more than once.", fname);
    if (has_size)
        return _tnu_shapeFromValue(vm, fname, size, shape, FALSE);
    return _tnu_shapeFromArgs(vm, fname, argc, argv, shape, FALSE);
}

static TensorType _tn_randFloatType(VM *vm, const char *fname, PiMap *kwargs)
{
    TensorType type = _tnu_dtype(vm, kwargs, TN_FLOAT64);
    if (!_tnu_isFloatType(type))
        vm_errorf(vm, "tensor.%s dtype must be a floating-point dtype.", fname);
    return type;
}

// rand(2, 3) / rand([2, 3]) / rand(size=[2, 3]): uniform values in [0, 1).
Value tn_rand(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"size", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "random.rand", allowed, 2);
    int shape[MAX_TENSOR_DIMS];
    int ndim = _tn_randShape(vm, "random.rand", kwargs, argc, argv, shape);
    TensorType type = _tn_randFloatType(vm, "random.rand", kwargs);
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, type));
    for (int i = 0; i < result->size; i++)
        tensor_setFlat(result, i, _tnu_uniform());
    return NEW_OBJ(result);
}

// randn(...): standard normal values (Box-Muller).
Value tn_randn(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"size", "dtype"};
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "random.randn", allowed, 2);
    int shape[MAX_TENSOR_DIMS];
    int ndim = _tn_randShape(vm, "random.randn", kwargs, argc, argv, shape);
    TensorType type = _tn_randFloatType(vm, "random.randn", kwargs);
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, type));
    const double two_pi = 6.283185307179586476925286766559;
    for (int i = 0; i < result->size; i += 2)
    {
        double radius = sqrt(-2.0 * log(1.0 - _tnu_uniform())); // 1-u is in (0, 1]
        double angle = two_pi * _tnu_uniform();
        tensor_setFlat(result, i, radius * cos(angle));
        if (i + 1 < result->size)
            tensor_setFlat(result, i + 1, radius * sin(angle));
    }
    return NEW_OBJ(result);
}

// randint(low, high, size): integers in [low, high).
Value tn_randint(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"low", "high", "size", "dtype"};
    static const char *const names[] = {"low", "high", "size"};
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "random.randint", allowed, 4);
    if (argc > 3)
        vm_error(vm, "tensor.random.randint expects low, high, and size.");

    Value values[3];
    for (int i = 0; i < 3; i++)
        if (!_tnu_arg(vm, "random.randint", kwargs, argc, argv, i, names[i], &values[i]))
            vm_errorf(vm, "tensor.random.randint requires %s.", names[i]);

    if (!IS_NUM(values[0]) || !IS_NUM(values[1]) || !isfinite(AS_NUM(values[0])) ||
        !isfinite(AS_NUM(values[1])) || floor(AS_NUM(values[0])) != AS_NUM(values[0]) ||
        floor(AS_NUM(values[1])) != AS_NUM(values[1]))
        vm_error(vm, "tensor.random.randint low and high must be integers.");
    double low = AS_NUM(values[0]), high = AS_NUM(values[1]);
    if (high <= low)
        vm_error(vm, "tensor.random.randint requires low < high.");

    int shape[MAX_TENSOR_DIMS];
    int ndim = _tnu_shapeFromValue(vm, "random.randint", values[2], shape, FALSE);
    TensorType type = _tnu_dtype(vm, kwargs, TN_INT64);
    if (type == TN_BOOL)
        vm_error(vm, "tensor.random.randint dtype cannot be bool.");
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, type));
    double span = high - low;
    for (int i = 0; i < result->size; i++)
    {
        double value = low + floor(_tnu_uniform() * span);
        tensor_setFlat(result, i, value >= high ? high - 1.0 : value);
    }
    return NEW_OBJ(result);
}

// shuffle(t): shuffles the rows (first axis) of a tensor in place,
// and returns the tensor.
Value tn_shuffle(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.random.shuffle expects a tensor.");
    PiTensor *tensor = AS_TENSOR(argv[0]);
    if (tensor->ndim < 1)
        vm_error(vm, "tensor.random.shuffle expects a tensor with at least one dimension.");
    int rows = tensor->shape[0];
    int row_size = rows == 0 ? 0 : tensor->size / rows;
    for (int i = rows - 1; i > 0; i--)
    {
        int j = _tnu_below(i + 1);
        if (j == i)
            continue;
        for (int k = 0; k < row_size; k++)
        {
            double value = tensor_getFlat(tensor, i * row_size + k);
            tensor_setFlat(tensor, i * row_size + k,
                           tensor_getFlat(tensor, j * row_size + k));
            tensor_setFlat(tensor, j * row_size + k, value);
        }
    }
    return NEW_OBJ(tensor);
}
