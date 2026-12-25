#include "tn_math.h"

#include <math.h>

#include "pi_tensor.h"
#include "../../pi_vm.h"
#include "../../pi_func.h"
#include "tn_util.h"

static bool _tn_sameShape(PiTensor *a, PiTensor *b)
{
    if (a->ndim != b->ndim)
        return FALSE;
    for (int i = 0; i < a->ndim; i++)
        if (a->shape[i] != b->shape[i])
            return FALSE;
    return TRUE;
}

static double _tn_binaryValue(int operation, double a, double b)
{
    switch (operation)
    {
    case 0:
        return fmax(a, b);
    case 1:
        return fmin(a, b);
    case 2:
        return a == b;
    case 3:
        return a < b;
    case 4:
        return a <= b;
    case 5:
        return a > b;
    case 6:
        return a >= b;
    case 7:
        return pow(a, b);
    case 8:
        return a * b;
    case 9:
        return a + b;
    case 10:
        return a - b;
    case 11:
        return a / b;
    }
    return 0.0;
}

/* Flat index into `t` for element `index` of a broadcast result. */
static int _tn_broadcastIndex(PiTensor *t, int index, int ndim, const int *shape)
{
    int flat = 0, stride = 1;
    for (int axis = ndim - 1; axis >= 0; axis--)
    {
        int coord = index % shape[axis];
        index /= shape[axis];

        int own = axis - (ndim - t->ndim);
        if (own < 0)
            continue;
        if (t->shape[own] != 1)
            flat += coord * stride;
        stride *= t->shape[own];
    }
    return flat;
}

static Value _tn_binary(VM *vm, int argc, Value *argv, int operation,
                        bool boolean_result)
{
    if (argc < 2)
        vm_error(vm, "tensor binary operation expects two operands.");

    PiTensor *left = IS_TENSOR(argv[0]) ? AS_TENSOR(argv[0]) : NULL;
    PiTensor *right = IS_TENSOR(argv[1]) ? AS_TENSOR(argv[1]) : NULL;
    if ((!left && !IS_NUM(argv[0])) || (!right && !IS_NUM(argv[1])))
        vm_error(vm, "tensor binary operation expects numeric operands.");
    if (!left && !right)
        return NEW_NUM(_tn_binaryValue(operation, AS_NUM(argv[0]), AS_NUM(argv[1])));

    /* NumPy style broadcasting, the same rule the operators use. */
    int left_ndim = left ? left->ndim : 0;
    int right_ndim = right ? right->ndim : 0;
    int ndim = left_ndim > right_ndim ? left_ndim : right_ndim;
    if (ndim > MAX_TENSOR_DIMS)
        vm_error(vm, "tensor has too many dimensions.");

    int shape[MAX_TENSOR_DIMS];
    for (int axis = 0; axis < ndim; axis++)
    {
        int li = axis - (ndim - left_ndim);
        int ri = axis - (ndim - right_ndim);
        int ldim = li < 0 ? 1 : left->shape[li];
        int rdim = ri < 0 ? 1 : right->shape[ri];
        if (ldim != rdim && ldim != 1 && rdim != 1)
            vm_error(vm, "tensor binary operands have shapes that cannot be broadcast.");
        shape[axis] = ldim == 1 ? rdim : ldim;
    }

    TensorType type = boolean_result ? TN_BOOL : (left ? left->type : right->type);
    /* 4 ** 0.5 must not be truncated back to an integer tensor. */
    if (operation == 7 && left && !right &&
        (AS_NUM(argv[1]) < 0 || AS_NUM(argv[1]) != floor(AS_NUM(argv[1]))))
        type = _tnu_floatType(type);

    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(ndim, shape, type));
    for (int i = 0; i < result->size; i++)
    {
        double a = left ? tensor_getFlat(left, _tn_broadcastIndex(left, i, ndim, shape))
                        : AS_NUM(argv[0]);
        double b = right ? tensor_getFlat(right, _tn_broadcastIndex(right, i, ndim, shape))
                         : AS_NUM(argv[1]);
        tensor_setFlat(result, i, _tn_binaryValue(operation, a, b));
    }
    return NEW_OBJ(result);
}

Value tn_add(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.add expects two tensors");
    return _tn_binary(vm, argc, argv, 9, FALSE);
}

Value tn_sub(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.sub expects two tensors");
    return _tn_binary(vm, argc, argv, 10, FALSE);
}

Value tn_mult(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 8, FALSE);
}

Value tn_div(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.div expects two tensors");
    return _tn_binary(vm, argc, argv, 11, FALSE);
}

Value tn_addOp(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 9, FALSE);
}

Value tn_subOp(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 10, FALSE);
}

Value tn_divOp(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 11, FALSE);
}

Value tn_pow(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 7, FALSE);
}

Value tn_neg(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.neg expects a tensor.");
    PiTensor *source = AS_TENSOR(argv[0]);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(source->ndim, source->shape, source->type));
    for (int i = 0; i < source->size; i++)
        tensor_setFlat(result, i, -tensor_getFlat(source, i));
    return NEW_OBJ(result);
}

Value tn_map(VM *vm, int argc, Value *argv)
{
    return tn_apply(vm, argc, argv);
}

Value tn_maximum(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 0, FALSE);
}

Value tn_minimum(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 1, FALSE);
}

Value tn_where(VM *vm, int argc, Value *argv)
{
    if (argc < 3)
        vm_error(vm, "tensor.where expects condition, x, and y.");
    PiTensor *condition = IS_TENSOR(argv[0]) ? AS_TENSOR(argv[0]) : NULL;
    PiTensor *x = IS_TENSOR(argv[1]) ? AS_TENSOR(argv[1]) : NULL;
    PiTensor *y = IS_TENSOR(argv[2]) ? AS_TENSOR(argv[2]) : NULL;
    if ((!condition && !IS_BOOL(argv[0]) && !IS_NUM(argv[0])) ||
        (!x && !IS_NUM(argv[1])) || (!y && !IS_NUM(argv[2])))
        vm_error(vm, "tensor.where expects numeric or boolean values.");

    PiTensor *shape_tensor = condition ? condition : (x ? x : y);
    if (!shape_tensor)
    {
        bool choose_x = IS_BOOL(argv[0]) ? AS_BOOL(argv[0]) : AS_NUM(argv[0]) != 0.0;
        return choose_x ? argv[1] : argv[2];
    }
    if ((condition && x && !_tn_sameShape(condition, x)) ||
        (condition && y && !_tn_sameShape(condition, y)) ||
        (x && y && !_tn_sameShape(x, y)))
        vm_error(vm, "tensor.where tensor operands must have matching shapes.");

    TensorType type = x ? x->type : (y ? y->type : TN_FLOAT64);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(shape_tensor->ndim, shape_tensor->shape, type));
    for (int i = 0; i < shape_tensor->size; i++)
    {
        bool choose_x = condition
                            ? tensor_getFlat(condition, i) != 0.0
                            : (IS_BOOL(argv[0]) ? AS_BOOL(argv[0]) : AS_NUM(argv[0]) != 0.0);
        double x_value = x ? tensor_getFlat(x, i) : AS_NUM(argv[1]);
        double y_value = y ? tensor_getFlat(y, i) : AS_NUM(argv[2]);
        tensor_setFlat(result, i, choose_x ? x_value : y_value);
    }
    return NEW_OBJ(result);
}

Value tn_eq(VM *vm, int argc, Value *argv) { return _tn_binary(vm, argc, argv, 2, TRUE); }
Value tn_lt(VM *vm, int argc, Value *argv) { return _tn_binary(vm, argc, argv, 3, TRUE); }
Value tn_le(VM *vm, int argc, Value *argv) { return _tn_binary(vm, argc, argv, 4, TRUE); }
Value tn_gt(VM *vm, int argc, Value *argv) { return _tn_binary(vm, argc, argv, 5, TRUE); }
Value tn_ge(VM *vm, int argc, Value *argv) { return _tn_binary(vm, argc, argv, 6, TRUE); }

Value tn_mapUnary(VM *vm, PiTensor *source, double (*fn)(double), bool keep_dtype)
{
    TensorType type = keep_dtype ? source->type : _tnu_floatType(source->type);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(source->ndim, source->shape, type));
    for (int i = 0; i < source->size; i++)
        tensor_setFlat(result, i, fn(tensor_getFlat(source, i)));
    return NEW_OBJ(result);
}

static double _tn_signValue(double x) { return isnan(x) ? x : (x > 0.0) - (x < 0.0); }

static Value _tn_unary(VM *vm, int argc, Value *argv, double (*fn)(double),
                       bool keep_dtype, const char *name)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_errorf(vm, "tensor.%s expects a tensor.", name);
    return tn_mapUnary(vm, AS_TENSOR(argv[0]), fn, keep_dtype);
}

Value tn_exp(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, exp, FALSE, "exp"); }
Value tn_log(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, log, FALSE, "log"); }
Value tn_sqrt(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, sqrt, FALSE, "sqrt"); }
Value tn_abs(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, fabs, TRUE, "abs"); }
Value tn_sign(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, _tn_signValue, TRUE, "sign"); }

Value tn_apply(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_FUN(argv[1]))
        vm_error(vm, "tensor.apply expects a tensor and a function");

    PiTensor *src = AS_TENSOR(argv[0]);
    PiTensor *result = NULL;

    for (int i = 0; i < src->size; i++)
    {
        Value arg = NEW_NUM(tensor_getFlat(src, i));
        Value out = call_func(vm, AS_FUN(argv[1]), 1, &arg, NEW_NIL());
        if (!IS_NUM(out) && !IS_BOOL(out))
            vm_error(vm, "tensor.apply function must return numbers or booleans");

        // the first result decides the dtype: boolean results give a bool tensor
        if (!result)
            result = (PiTensor *)add_obj(
                vm, new_tensorUninit(src->ndim, src->shape,
                                     IS_BOOL(out) ? TN_BOOL : src->type));
        else if ((result->type == TN_BOOL) != IS_BOOL(out))
            vm_error(vm, "tensor.apply function must return values of one type");

        tensor_setFlat(result, i, IS_BOOL(out) ? (AS_BOOL(out) ? 1.0 : 0.0) : AS_NUM(out));
    }

    if (!result) // empty tensor
        result = (PiTensor *)add_obj(vm, new_tensor(src->ndim, src->shape, src->type));
    return NEW_OBJ(result);
}

// tensor.clip(t, min, max): either bound may be nil, but not both.
Value tn_clip(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"min", "max"};
    if (argc < 1 || argc > 3 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.clip expects a tensor, min, and max.");
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "clip", allowed, 2);

    Value low_value = NEW_NIL(), high_value = NEW_NIL();
    _tnu_arg(vm, "clip", kwargs, argc, argv, 1, "min", &low_value);
    _tnu_arg(vm, "clip", kwargs, argc, argv, 2, "max", &high_value);
    bool has_low = !IS_NIL(low_value), has_high = !IS_NIL(high_value);
    if (!has_low && !has_high)
        vm_error(vm, "tensor.clip requires min or max.");
    if ((has_low && !IS_NUM(low_value)) || (has_high && !IS_NUM(high_value)))
        vm_error(vm, "tensor.clip bounds must be numbers or nil.");
    double low = has_low ? AS_NUM(low_value) : -INFINITY;
    double high = has_high ? AS_NUM(high_value) : INFINITY;
    if (low > high)
        vm_error(vm, "tensor.clip min must not be greater than max.");

    PiTensor *source = AS_TENSOR(argv[0]);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(source->ndim, source->shape, source->type));
    for (int i = 0; i < source->size; i++)
    {
        double x = tensor_getFlat(source, i);
        tensor_setFlat(result, i, x < low ? low : (x > high ? high : x));
    }
    return NEW_OBJ(result);
}

Value tn_matmult(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.math.matmult expects two tensors");

    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);

    if (a->ndim != 2 || b->ndim != 2 || a->shape[1] != b->shape[0])
        vm_error(vm, "tensor.math.matmult requires 2D tensors with compatible shapes");

    int shape[2] = {a->shape[0], b->shape[1]};
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensor(2, shape, a->type));
    for (int i = 0; i < a->shape[0]; i++)
        for (int j = 0; j < b->shape[1]; j++)
        {
            double sum = 0.0;
            for (int k = 0; k < a->shape[1]; k++)
                sum += tensor_get(a, (int[]){i, k}) * tensor_get(b, (int[]){k, j});
            tensor_set(result, (int[]){i, j}, sum);
        }
    return NEW_OBJ(result);
}

Value tn_outer(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.math.outer expects two tensors.");
    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);
    if (a->ndim != 1 || b->ndim != 1)
        vm_error(vm, "tensor.math.outer expects two vectors.");
    int shape[2] = {a->shape[0], b->shape[0]};
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(2, shape, TN_FLOAT64));
    for (int i = 0; i < shape[0]; i++)
        for (int j = 0; j < shape[1]; j++)
            tensor_set(result, (int[]){i, j},
                       tensor_getFlat(a, i) * tensor_getFlat(b, j));
    return NEW_OBJ(result);
}

Value tn_dot(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.math.dot expects two tensors.");
    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);
    if (a->ndim != 1 || b->ndim != 1)
        return tn_matmult(vm, argc, argv);
    if (a->shape[0] != b->shape[0])
        vm_error(vm, "tensor.math.dot vectors must have the same length.");
    double total = 0.0;
    for (int i = 0; i < a->shape[0]; i++)
        total += tensor_getFlat(a, i) * tensor_getFlat(b, i);
    return _tnu_scalar(vm, _tnu_sumType(a->type), total);
}

Value tn_cross(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.math.cross expects two tensors.");
    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);
    if (a->ndim < 1 || a->shape[a->ndim - 1] != 3)
        vm_error(vm, "tensor.math.cross expects tensors whose last dimension is 3.");
    if (a->ndim != b->ndim)
        vm_error(vm, "tensor.math.cross tensors must have matching shapes.");
    for (int d = 0; d < a->ndim; d++)
        if (a->shape[d] != b->shape[d])
            vm_error(vm, "tensor.math.cross tensors must have matching shapes.");

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(a->ndim, a->shape, TN_FLOAT64));
    for (int base = 0; base < a->size; base += 3)
    {
        double a0 = tensor_getFlat(a, base), a1 = tensor_getFlat(a, base + 1),
               a2 = tensor_getFlat(a, base + 2);
        double b0 = tensor_getFlat(b, base), b1 = tensor_getFlat(b, base + 1),
               b2 = tensor_getFlat(b, base + 2);
        tensor_setFlat(result, base, a1 * b2 - a2 * b1);
        tensor_setFlat(result, base + 1, a2 * b0 - a0 * b2);
        tensor_setFlat(result, base + 2, a0 * b1 - a1 * b0);
    }
    return NEW_OBJ(result);
}

Value tn_trace(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.math.trace expects a matrix.");
    PiTensor *a = AS_TENSOR(argv[0]);
    if (a->ndim != 2)
        vm_error(vm, "tensor.math.trace expects a matrix.");
    int n = a->shape[0] < a->shape[1] ? a->shape[0] : a->shape[1];
    double total = 0.0;
    for (int i = 0; i < n; i++)
        total += tensor_get(a, (int[]){i, i});
    return _tnu_scalar(vm, _tnu_sumType(a->type), total);
}