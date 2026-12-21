#include "tn_math.h"

#include <math.h>

#include "pi_tensor.h"
#include "../../src/pi_vm.h"
#include "../../src/pi_func.h"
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
        case 0:  return fmax(a, b);
        case 1:  return fmin(a, b);
        case 2:  return a == b;
        case 3:  return a < b;
        case 4:  return a <= b;
        case 5:  return a > b;
        case 6:  return a >= b;
        case 7:  return pow(a, b);
        case 8:  return a * b;
        case 9:  return a + b;
        case 10: return a - b;
        case 11: return a / b;
    }
    return 0.0;
}

static Value _tn_binary(VM *vm, int argc, Value *argv, int operation,
                        bool boolean_result)
{
    if (argc < 2)
        vm_error(vm, "tensor binary operation expects two operands.");

    PiTensor *left_tensor = IS_TENSOR(argv[0]) ? AS_TENSOR(argv[0]) : NULL;
    PiTensor *right_tensor = IS_TENSOR(argv[1]) ? AS_TENSOR(argv[1]) : NULL;
    if ((!left_tensor && !IS_NUM(argv[0])) ||
        (!right_tensor && !IS_NUM(argv[1])))
        vm_error(vm, "tensor binary operation expects numeric operands.");
    if (left_tensor && right_tensor && !_tn_sameShape(left_tensor, right_tensor))
        vm_error(vm, "tensor binary operands must have matching shapes.");
    if (!left_tensor && !right_tensor)
        return NEW_NUM(_tn_binaryValue(operation, AS_NUM(argv[0]), AS_NUM(argv[1])));

    PiTensor *shape_tensor = left_tensor ? left_tensor : right_tensor;
    TensorType type = boolean_result ? TN_BOOL : shape_tensor->type;
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(shape_tensor->ndim, shape_tensor->shape, type));
    for (int i = 0; i < shape_tensor->size; i++)
    {
        double a = left_tensor ? tensor_getFlat(left_tensor, i) : AS_NUM(argv[0]);
        double b = right_tensor ? tensor_getFlat(right_tensor, i) : AS_NUM(argv[1]);
        tensor_setFlat(result, i, _tn_binaryValue(operation, a, b));
    }
    return NEW_OBJ(result);
}

static Value _elementwise_binary(VM *vm, PiTensor *a, PiTensor *b, double (*op)(double, double))
{
    if (a->ndim != b->ndim)
        vm_error(vm, "tensors must have same dimensions");

    for (int i = 0; i < a->ndim; i++)
        if (a->shape[i] != b->shape[i])
            vm_error(vm, "tensors must have same shape");

    PiTensor *result = (PiTensor *)add_obj(vm, new_tensor(a->ndim, a->shape, a->type));
    for (int i = 0; i < a->size; i++)
        tensor_setFlat(result, i, op(tensor_getFlat(a, i), tensor_getFlat(b, i)));
    return NEW_OBJ(result);
}

static double _op_add(double a, double b) { return a + b; }
static double _op_sub(double a, double b) { return a - b; }
static double _op_div(double a, double b) { return a / b; }

Value tn_add(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.add expects two tensors");
    return _elementwise_binary(vm, AS_TENSOR(argv[0]), AS_TENSOR(argv[1]), _op_add);
}

Value tn_sub(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.sub expects two tensors");
    return _elementwise_binary(vm, AS_TENSOR(argv[0]), AS_TENSOR(argv[1]), _op_sub);
}

Value tn_mult(VM *vm, int argc, Value *argv)
{
    return _tn_binary(vm, argc, argv, 8, FALSE);
}

Value tn_div(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.div expects two tensors");
    return _elementwise_binary(vm, AS_TENSOR(argv[0]), AS_TENSOR(argv[1]), _op_div);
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

enum
{
    TN_UN_EXP,
    TN_UN_LOG,
    TN_UN_SQRT,
    TN_UN_ABS,
    TN_UN_SIGN
};

static Value _tn_unary(VM *vm, int argc, Value *argv, int operation, const char *name)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_errorf(vm, "tensor.%s expects a tensor.", name);
    PiTensor *source = AS_TENSOR(argv[0]);
    // exp/log/sqrt always produce floats, abs/sign keep the input dtype
    TensorType type = (operation == TN_UN_ABS || operation == TN_UN_SIGN)
                          ? source->type
                          : _tnu_floatType(source->type);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(source->ndim, source->shape, type));
    for (int i = 0; i < source->size; i++)
    {
        double x = tensor_getFlat(source, i);
        double y = x;
        switch (operation)
        {
        case TN_UN_EXP:
            y = exp(x);
            break;
        case TN_UN_LOG:
            y = log(x);
            break;
        case TN_UN_SQRT:
            y = sqrt(x);
            break;
        case TN_UN_ABS:
            y = fabs(x);
            break;
        case TN_UN_SIGN:
            y = isnan(x) ? x : (x > 0.0) - (x < 0.0);
            break;
        }
        tensor_setFlat(result, i, y);
    }
    return NEW_OBJ(result);
}

Value tn_exp(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, TN_UN_EXP, "exp"); }
Value tn_log(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, TN_UN_LOG, "log"); }
Value tn_sqrt(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, TN_UN_SQRT, "sqrt"); }
Value tn_abs(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, TN_UN_ABS, "abs"); }
Value tn_sign(VM *vm, int argc, Value *argv) { return _tn_unary(vm, argc, argv, TN_UN_SIGN, "sign"); }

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
