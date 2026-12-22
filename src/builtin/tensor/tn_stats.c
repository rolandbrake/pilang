#include "tn_stats.h"

#include <math.h>
#include <stdlib.h>

#include "pi_tensor.h"
#include "tn_util.h"

static double _tn_meanOf(PiTensor *tensor)
{
    double total = 0.0;
    for (int i = 0; i < tensor->size; i++)
        total += tensor_getFlat(tensor, i);
    return total / tensor->size;
}

// Sample covariance (n - 1) of two tensors with the same number of elements.
Value tn_covariance(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.stats.cov expects two tensors.");

    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);
    if (a->size != b->size)
        vm_error(vm, "tensor.stats.cov requires tensors of equal size.");
    if (a->size < 2)
        vm_error(vm, "tensor.stats.cov needs at least 2 elements.");

    double mean_a = _tn_meanOf(a);
    double mean_b = _tn_meanOf(b);
    double sum = 0.0;
    for (int i = 0; i < a->size; i++)
        sum += (tensor_getFlat(a, i) - mean_a) * (tensor_getFlat(b, i) - mean_b);
    return _tnu_scalar(vm, TN_FLOAT64, sum / (a->size - 1));
}

// Pearson correlation, always within [-1, 1]. Returns 0 when either input is constant.
Value tn_correlation(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.stats.corrcoef expects two tensors.");

    PiTensor *a = AS_TENSOR(argv[0]);
    PiTensor *b = AS_TENSOR(argv[1]);
    if (a->size != b->size)
        vm_error(vm, "tensor.stats.corrcoef requires tensors of equal size.");
    if (a->size < 2)
        vm_error(vm, "tensor.stats.corrcoef needs at least 2 elements.");

    double mean_a = _tn_meanOf(a);
    double mean_b = _tn_meanOf(b);
    double cross = 0.0, squares_a = 0.0, squares_b = 0.0;
    for (int i = 0; i < a->size; i++)
    {
        double da = tensor_getFlat(a, i) - mean_a;
        double db = tensor_getFlat(b, i) - mean_b;
        cross += da * db;
        squares_a += da * da;
        squares_b += db * db;
    }
    if (squares_a == 0.0 || squares_b == 0.0)
        return _tnu_scalar(vm, TN_FLOAT64, 0.0);

    // One square root of the combined sums, then clamp so rounding can never
    // push the result outside [-1, 1].
    double r = cross / sqrt(squares_a * squares_b);
    return _tnu_scalar(vm, TN_FLOAT64, r > 1.0 ? 1.0 : (r < -1.0 ? -1.0 : r));
}

Value tn_cov(VM *vm, int argc, Value *argv)
{
    return tn_covariance(vm, argc, argv);
}

Value tn_corrcoef(VM *vm, int argc, Value *argv)
{
    return tn_correlation(vm, argc, argv);
}

static double _tn_kPercentile(double *v, int n, void *ctx)
{
    double q = *(double *)ctx;
    qsort(v, (size_t)n, sizeof(double), _tnu_compareDouble);
    double position = q / 100.0 * (n - 1);
    int lower = (int)floor(position);
    int upper = (int)ceil(position);
    return v[lower] + (v[upper] - v[lower]) * (position - lower);
}

// Most frequent value; the smallest one wins a tie.
static double _tn_kMode(double *v, int n, void *ctx)
{
    (void)ctx;
    qsort(v, (size_t)n, sizeof(double), _tnu_compareDouble);
    double best = v[0];
    int best_count = 0;
    for (int i = 0; i < n;)
    {
        int j = i;
        while (j < n && v[j] == v[i])
            j++;
        if (j - i > best_count)
        {
            best_count = j - i;
            best = v[i];
        }
        i = j;
    }
    return best;
}

// percentile(t, q, dim, keepdim): q in [0, 100], linear interpolation.
Value tn_percentile(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"q", "dim", "keepdim"};
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.stats.percentile expects a tensor, q, and optional dim.");
    PiTensor *src = AS_TENSOR(argv[0]);
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "stats.percentile", allowed, 3);

    Value q_value;
    if (!_tnu_arg(vm, "stats.percentile", kwargs, argc, argv, 1, "q", &q_value))
        vm_error(vm, "tensor.stats.percentile requires q.");
    if (!IS_NUM(q_value) || !(AS_NUM(q_value) >= 0.0 && AS_NUM(q_value) <= 100.0))
        vm_error(vm, "tensor.stats.percentile q must be a number between 0 and 100.");
    double q = AS_NUM(q_value);

    TnAxisSpec spec = _tnu_axisSpec(vm, "stats.percentile", src, kwargs, argc, argv, 2);
    return _tnu_reduceAxis(vm, "stats.percentile", src, spec, _tnu_floatType(src->type),
                           FALSE, 1, _tn_kPercentile, &q);
}

// mode(t, dim, keepdim): most frequent value.
Value tn_mode(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"dim", "keepdim"};
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.stats.mode expects a tensor and optional dim.");
    PiTensor *src = AS_TENSOR(argv[0]);
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "stats.mode", allowed, 2);
    TnAxisSpec spec = _tnu_axisSpec(vm, "stats.mode", src, kwargs, argc, argv, 1);
    return _tnu_reduceAxis(vm, "stats.mode", src, spec, src->type, FALSE, 1,
                           _tn_kMode, NULL);
}

// zscore(t, dim): (x - mean) / std, over everything when dim is nil/omitted.
// Uses the sample standard deviation (ddof=1) unless ddof=0 is passed.
Value tn_zscore(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"dim", "ddof"};
    if (argc < 1 || argc > 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.stats.zscore expects a tensor and optional dim.");
    PiTensor *src = AS_TENSOR(argv[0]);
    PiMap *kwargs = _kw_map(vm);
    _tnu_validateKeywords(vm, kwargs, "stats.zscore", allowed, 2);
    TnAxisSpec spec = _tnu_axisSpec(vm, "stats.zscore", src, kwargs, argc, argv, 1);
    int ddof = _tnu_ddof(vm, "stats.zscore", kwargs);

    int outer = 1, inner = 1, axis_size = src->size;
    if (!spec.full)
    {
        axis_size = src->shape[spec.dim];
        for (int d = 0; d < spec.dim; d++)
            outer *= src->shape[d];
        for (int d = spec.dim + 1; d < src->ndim; d++)
            inner *= src->shape[d];
    }
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(src->ndim, src->shape, _tnu_floatType(src->type)));
    for (int o = 0; o < outer; o++)
        for (int in = 0; in < inner; in++)
        {
            double total = 0.0;
            for (int a = 0; a < axis_size; a++)
                total += tensor_getFlat(src, (o * axis_size + a) * inner + in);
            double mean = axis_size ? total / axis_size : 0.0;
            double squares = 0.0;
            for (int a = 0; a < axis_size; a++)
            {
                double d = tensor_getFlat(src, (o * axis_size + a) * inner + in) - mean;
                squares += d * d;
            }
            double deviation = axis_size - ddof > 0 ? sqrt(squares / (axis_size - ddof)) : NAN;
            if (axis_size > 0 && !(deviation > 0.0))
                vm_error(vm, "tensor.stats.zscore is undefined for zero or undefined standard deviation.");
            for (int a = 0; a < axis_size; a++)
            {
                int index = (o * axis_size + a) * inner + in;
                tensor_setFlat(result, index, (tensor_getFlat(src, index) - mean) / deviation);
            }
        }
    return NEW_OBJ(result);
}
