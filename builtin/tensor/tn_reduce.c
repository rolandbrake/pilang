#include "tn_reduce.h"

#include <limits.h>
#include <math.h>

#include "../pi_kwargs.h"
#include "../../src/pi_func.h"
#include "tn_util.h"

enum
{
    TN_RD_SUM,
    TN_RD_MEAN,
    TN_RD_MIN,
    TN_RD_MAX,
    TN_RD_PROD,
    TN_RD_ARGMAX,
    TN_RD_ARGMIN,
    TN_RD_ANY,
    TN_RD_ALL,
    TN_RD_VAR,
    TN_RD_STD,
    TN_RD_MEDIAN
};

static double _tn_kSum(double *v, int n, void *ctx)
{
    (void)ctx;
    double total = 0.0;
    for (int i = 0; i < n; i++)
        total += v[i];
    return total;
}

static double _tn_kProd(double *v, int n, void *ctx)
{
    (void)ctx;
    double total = 1.0;
    for (int i = 0; i < n; i++)
        total *= v[i];
    return total;
}

static double _tn_kMean(double *v, int n, void *ctx)
{
    return n == 0 ? NAN : _tn_kSum(v, n, ctx) / n;
}

static double _tn_kMin(double *v, int n, void *ctx)
{
    (void)ctx;
    double best = v[0];
    for (int i = 1; i < n; i++)
        if (v[i] < best)
            best = v[i];
    return best;
}

static double _tn_kMax(double *v, int n, void *ctx)
{
    (void)ctx;
    double best = v[0];
    for (int i = 1; i < n; i++)
        if (v[i] > best)
            best = v[i];
    return best;
}

static double _tn_kArgmin(double *v, int n, void *ctx)
{
    (void)ctx;
    int best = 0;
    for (int i = 1; i < n; i++)
        if (v[i] < v[best])
            best = i;
    return best;
}

static double _tn_kArgmax(double *v, int n, void *ctx)
{
    (void)ctx;
    int best = 0;
    for (int i = 1; i < n; i++)
        if (v[i] > v[best])
            best = i;
    return best;
}

static double _tn_kAny(double *v, int n, void *ctx)
{
    (void)ctx;
    for (int i = 0; i < n; i++)
        if (v[i] != 0.0)
            return 1.0;
    return 0.0;
}

static double _tn_kAll(double *v, int n, void *ctx)
{
    (void)ctx;
    for (int i = 0; i < n; i++)
        if (v[i] == 0.0)
            return 0.0;
    return 1.0;
}

static double _tn_kVar(double *v, int n, void *ctx)
{
    int ddof = *(int *)ctx;
    if (n - ddof <= 0)
        return NAN;
    double mean = _tn_kSum(v, n, NULL) / n;
    double total = 0.0;
    for (int i = 0; i < n; i++)
        total += (v[i] - mean) * (v[i] - mean);
    return total / (n - ddof);
}

static double _tn_kStd(double *v, int n, void *ctx)
{
    return sqrt(_tn_kVar(v, n, ctx));
}

static double _tn_kMedian(double *v, int n, void *ctx)
{
    (void)ctx;
    qsort(v, (size_t)n, sizeof(double), _tnu_compareDouble);
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

static Value _tn_reduceKind(VM *vm, const char *fname, int kind, PiTensor *src,
                            PiMap *kwargs, int argc, Value *argv, int first)
{
    static const char *const allowed[] = {"dim", "keepdim", "ddof"};
    bool uses_ddof = kind == TN_RD_VAR || kind == TN_RD_STD;
    _tnu_validateKeywords(vm, kwargs, fname, allowed, uses_ddof ? 3 : 2);
    TnAxisSpec spec = _tnu_axisSpec(vm, fname, src, kwargs, argc, argv, first);
    int ddof = uses_ddof ? _tnu_ddof(vm, fname, kwargs) : 0;

    TnAxisFn fn = _tn_kSum;
    TensorType type = src->type;
    bool boolean_out = FALSE;
    int min_len = 0;
    void *context = NULL;
    switch (kind)
    {
        case TN_RD_SUM:    fn = _tn_kSum;    type = _tnu_sumType(src->type); break;
        case TN_RD_PROD:   fn = _tn_kProd;   type = _tnu_sumType(src->type); break;
        case TN_RD_MEAN:   fn = _tn_kMean;   type = _tnu_floatType(src->type); break;
        case TN_RD_MIN:    fn = _tn_kMin;    min_len = 1; break;
        case TN_RD_MAX:    fn = _tn_kMax;    min_len = 1; break;
        case TN_RD_ARGMIN: fn = _tn_kArgmin; type = TN_INT64; min_len = 1; break;
        case TN_RD_ARGMAX: fn = _tn_kArgmax; type = TN_INT64; min_len = 1; break;
        case TN_RD_ANY:    fn = _tn_kAny;    type = TN_BOOL; boolean_out = TRUE; break;
        case TN_RD_ALL:    fn = _tn_kAll;    type = TN_BOOL; boolean_out = TRUE; break;
        case TN_RD_VAR:    fn = _tn_kVar;    type = _tnu_floatType(src->type); context = &ddof; break;
        case TN_RD_STD:    fn = _tn_kStd;    type = _tnu_floatType(src->type); context = &ddof; break;
        case TN_RD_MEDIAN: fn = _tn_kMedian; type = _tnu_floatType(src->type); min_len = 1; break;
    }
    return _tnu_reduceAxis(vm, fname, src, spec, type, boolean_out, min_len, fn, context);
}

static Value _tn_reduceEntry(VM *vm, const char *fname, int kind, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_errorf(vm, "tensor.%s expects a tensor and optional dim and keepdim.", fname);
    return _tn_reduceKind(vm, fname, kind, AS_TENSOR(argv[0]), _kw_map(vm),
                          argc, argv, 1);
}

Value tn_sum(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "sum", TN_RD_SUM, argc, argv); }
Value tn_mean(VM *vm, int argc, Value *argv)   { return _tn_reduceEntry(vm, "mean", TN_RD_MEAN, argc, argv); }
Value tn_min(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "min", TN_RD_MIN, argc, argv); }
Value tn_max(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "max", TN_RD_MAX, argc, argv); }
Value tn_prod(VM *vm, int argc, Value *argv)   { return _tn_reduceEntry(vm, "prod", TN_RD_PROD, argc, argv); }
Value tn_argmax(VM *vm, int argc, Value *argv) { return _tn_reduceEntry(vm, "argmax", TN_RD_ARGMAX, argc, argv); }
Value tn_argmin(VM *vm, int argc, Value *argv) { return _tn_reduceEntry(vm, "argmin", TN_RD_ARGMIN, argc, argv); }
Value tn_any(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "any", TN_RD_ANY, argc, argv); }
Value tn_all(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "all", TN_RD_ALL, argc, argv); }
Value tn_var(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "variance", TN_RD_VAR, argc, argv); }
Value tn_std(VM *vm, int argc, Value *argv)    { return _tn_reduceEntry(vm, "std", TN_RD_STD, argc, argv); }
Value tn_median(VM *vm, int argc, Value *argv) { return _tn_reduceEntry(vm, "median", TN_RD_MEDIAN, argc, argv); }

// tensor.reduce(t, "sum", dim, keepdim): picks the reduction by name or pass a lambda.
Value tn_reduce(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.reduce expects a tensor and an operation name or binary function.");

    /* Fold-style: reduce(tensor, fn, initial) — accumulate left to right. */
    if (IS_FUN(argv[1]))
    {
        if (argc < 3 || !IS_NUM(argv[2]))
            vm_error(vm, "tensor.reduce with a binary function expects an initial value.");

        PiTensor *tensor = AS_TENSOR(argv[0]);
        Value init = argv[2];
        for (int i = 0; i < tensor->size; i++)
        {
            Value args[2] = {init, NEW_NUM(tensor_getFlat(tensor, i))};
            init = call_func(vm, AS_FUN(argv[1]), 2, args, NEW_NIL());
        }
        return init;
    }

    /* Named reduction: reduce(tensor, "sum", dim?, keepdim?). */
    if (!IS_STRING(argv[1]))
        vm_error(vm, "tensor.reduce expects an operation name or a binary function as the second argument.");

    static const struct
    {
        const char *name;
        int kind;
    } table[] = {
        {"sum", TN_RD_SUM},       {"mean", TN_RD_MEAN},     {"min", TN_RD_MIN},
        {"max", TN_RD_MAX},       {"prod", TN_RD_PROD},     {"argmax", TN_RD_ARGMAX},
        {"argmin", TN_RD_ARGMIN}, {"any", TN_RD_ANY},       {"all", TN_RD_ALL},
        {"variance", TN_RD_VAR},  {"var", TN_RD_VAR},       {"std", TN_RD_STD},
        {"median", TN_RD_MEDIAN},
    };
    const char *name = AS_CSTRING(argv[1]);
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++)
        if (strcmp(name, table[i].name) == 0)
            return _tn_reduceKind(vm, "reduce", table[i].kind, AS_TENSOR(argv[0]),
                                  _kw_map(vm), argc, argv, 2);

    vm_errorf(vm, "tensor.reduce unknown operation '%s'.", name);
    return NEW_NIL();
}

Value tn_cumsum(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.cumsum expects a tensor and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "dim");
    if (argc > 1 && _kw_get(kwargs, "dim", &(Value){0}))
        vm_error(vm, "tensor.cumsum dim was provided more than once.");

    PiTensor *src = AS_TENSOR(argv[0]);
    Value dim_value = argc > 1 ? argv[1] : NEW_NUM(-1);
    _kw_get(kwargs, "dim", &dim_value);
    if (!IS_NUM(dim_value) || floor(AS_NUM(dim_value)) != AS_NUM(dim_value) ||
        AS_NUM(dim_value) < INT_MIN || AS_NUM(dim_value) > INT_MAX)
        vm_error(vm, "tensor.cumsum dim must be an integer.");
    int dim = (int)AS_NUM(dim_value);
    if (dim < 0)
        dim += src->ndim;
    if (dim < 0 || dim >= src->ndim)
        vm_error(vm, "tensor.cumsum dim is out of range.");

    int axis_size = src->shape[dim];
    int outer = 1, inner = 1;
    for (int i = 0; i < dim; i++)
        outer *= src->shape[i];
    for (int i = dim + 1; i < src->ndim; i++)
        inner *= src->shape[i];
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(src->ndim, src->shape, src->type));
    for (int o = 0; o < outer; o++)
        for (int in = 0; in < inner; in++)
        {
            double sum = 0.0;
            for (int axis = 0; axis < axis_size; axis++)
            {
                int index = (o * axis_size + axis) * inner + in;
                sum += tensor_getFlat(src, index);
                tensor_setFlat(result, index, sum);
            }
        }
    return NEW_OBJ(result);
}
