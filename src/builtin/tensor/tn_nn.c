#include "tn_nn.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../pi_kwargs.h"
#include "tn_util.h"

static int _tn_dimValue(VM *vm, Value value, const char *name)
{
    if (!IS_NUM(value) || floor(AS_NUM(value)) != AS_NUM(value) ||
        AS_NUM(value) <= 0 || AS_NUM(value) > INT_MAX)
        vm_errorf(vm, "tensor.nn %s must be a positive integer.", name);
    return (int)AS_NUM(value);
}

static void _tn_poolSize(VM *vm, Value value, int *height, int *width,
                         const char *name)
{
    if (IS_NUM(value))
    {
        *height = *width = _tn_dimValue(vm, value, name);
        return;
    }
    if (!IS_LIST(value) && !IS_TUPLE(value))
        vm_errorf(vm, "tensor.nn %s must be an integer or a 2D size.", name);
    List *items = IS_LIST(value) ? AS_LIST(value)->items : AS_TUPLE(value)->items;
    if (items->size != 2)
        vm_errorf(vm, "tensor.nn %s must contain two dimensions.", name);
    *height = _tn_dimValue(vm, *(Value *)_list_getAt(items, 0), name);
    *width = _tn_dimValue(vm, *(Value *)_list_getAt(items, 1), name);
}

static void _tn_validateKeywords(VM *vm, PiMap *kwargs,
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
                known = TRUE;
        if (!known)
            vm_errorf(vm, "Unexpected tensor.nn keyword argument '%s'.", it.key);
    }
}

static Value _tn_elementwiseActivation(VM *vm, int argc, Value *argv, int kind)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.nn activation expects a tensor.");
    PiTensor *src = AS_TENSOR(argv[0]);
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(src->ndim, src->shape, src->type));
    for (int i = 0; i < src->size; i++)
    {
        double x = tensor_getFlat(src, i);
        double y = kind == 0 ? fmax(x, 0.0)
                             : kind == 1 ? 1.0 / (1.0 + exp(-x))
                                         : x;
        tensor_setFlat(result, i, y);
    }
    return NEW_OBJ(result);
}

// Validates that `value` is a 1-D tensor of the expected length.
static PiTensor *_tn_vectorArg(VM *vm, Value value, int length, const char *name)
{
    if (!IS_TENSOR(value))
        vm_errorf(vm, "tensor.nn %s must be a tensor.", name);
    PiTensor *tensor = AS_TENSOR(value);
    if (tensor->ndim != 1 || tensor->shape[0] != length)
        vm_errorf(vm, "tensor.nn %s must be a vector of length %d.", name, length);
    return tensor;
}

static double _tn_weight(PiTensor *matrix, int row, int col)
{
    return tensor_get(matrix, (int[]){row, col});
}

static void _tn_setWeight(PiTensor *matrix, int row, int col, double value)
{
    tensor_set(matrix, (int[]){row, col}, value);
}

static double _activation_value(const char *activation, double x)
{
    if (activation && strcmp(activation, "tanh") == 0)
        return tanh(x);
    if (activation && strcmp(activation, "relu") == 0)
        return x > 0.0 ? x : 0.0;
    return x;
}

static const char *_optional_activation(VM *vm, int argc, Value *argv, int index)
{
    if (argc <= index || IS_NIL(argv[index]))
        return NULL;
    if (!IS_STRING(argv[index]))
        vm_error(vm, "activation must be nil or a string.");
    return AS_CSTRING(argv[index]);
}

Value tn_linear(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || argc > 3 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]))
        vm_error(vm, "tensor.nn.linear expects input, weights, and optional bias tensors.");
    PiTensor *weights = AS_TENSOR(argv[1]);
    if (weights->ndim != 2)
        vm_error(vm, "tensor.nn.linear weights must be a matrix.");
    int out_features = weights->shape[0];
    int in_features = weights->shape[1];
    PiTensor *input = _tn_vectorArg(vm, argv[0], in_features, "linear input");
    PiTensor *bias = NULL;
    if (argc > 2 && !IS_NIL(argv[2]))
        bias = _tn_vectorArg(vm, argv[2], out_features, "linear bias");

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(1, &out_features, TN_FLOAT64));
    for (int o = 0; o < out_features; o++)
    {
        double sum = bias ? tensor_getFlat(bias, o) : 0.0;
        for (int i = 0; i < in_features; i++)
            sum += tensor_getFlat(input, i) * _tn_weight(weights, o, i);
        tensor_setFlat(result, o, sum);
    }
    return NEW_OBJ(result);
}

Value tn_conv2d(VM *vm, int argc, Value *argv)
{
    if (argc < 3 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]) || !IS_TENSOR(argv[2]))
        vm_error(vm, "tensor.conv2d expects input tensor, weight tensor, and bias tensor.");

    PiTensor *input = AS_TENSOR(argv[0]);
    PiTensor *weights = AS_TENSOR(argv[1]);
    const char *activation = _optional_activation(vm, argc, argv, 3);

    if (input->ndim != 3)
        vm_error(vm, "tensor.conv2d input must have shape [channels, height, width].");
    if (weights->ndim != 4)
        vm_error(vm, "tensor.conv2d weights must have shape [out_channels, in_channels, kernel_h, kernel_w].");

    int in_channels = input->shape[0];
    int in_h = input->shape[1];
    int in_w = input->shape[2];
    int out_channels = weights->shape[0];
    int weight_channels = weights->shape[1];
    int kernel_h = weights->shape[2];
    int kernel_w = weights->shape[3];

    if (weight_channels != in_channels)
        vm_error(vm, "tensor.conv2d channel mismatch.");
    if (kernel_h <= 0 || kernel_w <= 0 || kernel_h > in_h || kernel_w > in_w)
        vm_error(vm, "tensor.conv2d invalid kernel size.");

    PiTensor *bias = _tn_vectorArg(vm, argv[2], out_channels, "conv2d bias");

    int out_h = in_h - kernel_h + 1;
    int out_w = in_w - kernel_w + 1;
    int shape[3] = {out_channels, out_h, out_w};
    PiTensor *out = (PiTensor *)add_obj(vm, new_tensorUninit(3, shape, TN_FLOAT64));

    for (int oc = 0; oc < out_channels; oc++)
    {
        double b = tensor_getFlat(bias, oc);

        for (int oy = 0; oy < out_h; oy++)
        {
            for (int ox = 0; ox < out_w; ox++)
            {
                double sum = b;

                for (int ic = 0; ic < in_channels; ic++)
                {
                    int input_base = ic * input->strides[0] + oy * input->strides[1] + ox * input->strides[2];
                    int weight_base = oc * weights->strides[0] + ic * weights->strides[1];

                    for (int ky = 0; ky < kernel_h; ky++)
                    {
                        int input_row = input_base + ky * input->strides[1];
                        int weight_row = weight_base + ky * weights->strides[2];

                        for (int kx = 0; kx < kernel_w; kx++)
                        {
                            sum += tensor_getFlat(input, input_row + kx * input->strides[2]) *
                                   tensor_getFlat(weights, weight_row + kx * weights->strides[3]);
                        }
                    }
                }

                int out_index = oc * out->strides[0] + oy * out->strides[1] + ox * out->strides[2];
                tensor_setFlat(out, out_index, _activation_value(activation, sum));
            }
        }
    }

    return NEW_OBJ(out);
}

Value tn_avgpool2d(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.avgpool2d expects an input tensor.");

    PiTensor *input = AS_TENSOR(argv[0]);
    if (input->ndim != 3)
        vm_error(vm, "tensor.avgpool2d input must have shape [channels, height, width].");

    int kernel = 2;
    int stride = 2;

    if (argc >= 2)
    {
        if (!IS_NUM(argv[1]))
            vm_error(vm, "tensor.avgpool2d kernel size must be a number.");
        kernel = (int)AS_NUM(argv[1]);
    }
    if (argc >= 3)
    {
        if (!IS_NUM(argv[2]))
            vm_error(vm, "tensor.avgpool2d stride must be a number.");
        stride = (int)AS_NUM(argv[2]);
    }

    if (kernel <= 0 || stride <= 0)
        vm_error(vm, "tensor.avgpool2d kernel and stride must be positive.");
    if (kernel > input->shape[1] || kernel > input->shape[2])
        vm_error(vm, "tensor.avgpool2d kernel is larger than the input.");

    int channels = input->shape[0];
    int out_h = ((input->shape[1] - kernel) / stride) + 1;
    int out_w = ((input->shape[2] - kernel) / stride) + 1;
    int shape[3] = {channels, out_h, out_w};
    PiTensor *out = (PiTensor *)add_obj(vm, new_tensorUninit(3, shape, TN_FLOAT64));
    double area = (double)(kernel * kernel);

    for (int c = 0; c < channels; c++)
    {
        for (int oy = 0; oy < out_h; oy++)
        {
            for (int ox = 0; ox < out_w; ox++)
            {
                double sum = 0.0;
                int start_y = oy * stride;
                int start_x = ox * stride;

                for (int ky = 0; ky < kernel; ky++)
                {
                    int input_row = c * input->strides[0] + (start_y + ky) * input->strides[1] + start_x * input->strides[2];

                    for (int kx = 0; kx < kernel; kx++)
                        sum += tensor_getFlat(input, input_row + kx * input->strides[2]);
                }

                int out_index = c * out->strides[0] + oy * out->strides[1] + ox * out->strides[2];
                tensor_setFlat(out, out_index, sum / area);
            }
        }
    }

    return NEW_OBJ(out);
}

Value tn_maxpool2d(VM *vm, int argc, Value *argv)
{
    static const char *const allowed[] = {"kernel_size", "stride"};
    PiMap *kwargs = _kw_map(vm);
    _tn_validateKeywords(vm, kwargs, allowed, 2);
    if (argc < 1 || argc > 3 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.nn.maxpool2d expects an input and optional kernel/stride.");

    Value kernel_value, stride_value;
    bool has_kernel = _kw_get(kwargs, "kernel_size", &kernel_value);
    bool has_stride = _kw_get(kwargs, "stride", &stride_value);
    if ((argc > 1 && has_kernel) || (argc > 2 && has_stride))
        vm_error(vm, "tensor.nn.maxpool2d argument was provided more than once.");
    if (argc > 1)
    {
        kernel_value = argv[1];
        has_kernel = TRUE;
    }
    if (argc > 2)
    {
        stride_value = argv[2];
        has_stride = TRUE;
    }
    if (!has_kernel)
        kernel_value = NEW_NUM(2);

    int kh, kw, sh, sw;
    _tn_poolSize(vm, kernel_value, &kh, &kw, "kernel_size");
    if (has_stride)
        _tn_poolSize(vm, stride_value, &sh, &sw, "stride");
    else
        sh = kh, sw = kw;

    PiTensor *input = AS_TENSOR(argv[0]);
    if (input->ndim != 3 || kh > input->shape[1] || kw > input->shape[2])
        vm_error(vm, "tensor.nn.maxpool2d expects [channels, height, width] and a fitting kernel.");
    int out_h = (input->shape[1] - kh) / sh + 1;
    int out_w = (input->shape[2] - kw) / sw + 1;
    int shape[3] = {input->shape[0], out_h, out_w};
    PiTensor *result = (PiTensor *)add_obj(vm, new_tensorUninit(3, shape, input->type));
    for (int c = 0; c < shape[0]; c++)
        for (int y = 0; y < out_h; y++)
            for (int x = 0; x < out_w; x++)
            {
                double maximum = -INFINITY;
                for (int ky = 0; ky < kh; ky++)
                    for (int kx = 0; kx < kw; kx++)
                    {
                        double value = tensor_get(input, (int[]){c, y * sh + ky, x * sw + kx});
                        if (value > maximum)
                            maximum = value;
                    }
                tensor_set(result, (int[]){c, y, x}, maximum);
            }
    return NEW_OBJ(result);
}

Value tn_dense(VM *vm, int argc, Value *argv)
{
    if (argc < 3 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]) || !IS_TENSOR(argv[2]))
        vm_error(vm, "tensor.dense expects input, weight, and bias tensors.");

    PiTensor *weights = AS_TENSOR(argv[1]);
    const char *activation = _optional_activation(vm, argc, argv, 3);
    if (weights->ndim != 2)
        vm_error(vm, "tensor.dense weights must have shape [out_features, in_features].");

    int out_features = weights->shape[0];
    int in_features = weights->shape[1];
    PiTensor *input = _tn_vectorArg(vm, argv[0], in_features, "dense input");
    PiTensor *bias = _tn_vectorArg(vm, argv[2], out_features, "dense bias");

    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(1, &out_features, TN_FLOAT64));
    for (int o = 0; o < out_features; o++)
    {
        double sum = tensor_getFlat(bias, o);
        for (int i = 0; i < in_features; i++)
            sum += tensor_getFlat(input, i) * _tn_weight(weights, o, i);
        tensor_setFlat(result, o, _activation_value(activation, sum));
    }
    return NEW_OBJ(result);
}

Value tn_trainClassifierHead(VM *vm, int argc, Value *argv)
{
    if (argc < 7 || !IS_TENSOR(argv[0]) || !IS_TENSOR(argv[1]) || !IS_TENSOR(argv[2]) ||
        !IS_TENSOR(argv[3]) || !IS_TENSOR(argv[4]) || !IS_NUM(argv[5]) || !IS_NUM(argv[6]))
        vm_error(vm, "tensor.train_classifier_head expects feature, f6 weight and bias, output weight and bias tensors, label, learning_rate.");

    PiTensor *f6_w = AS_TENSOR(argv[1]);
    PiTensor *out_w = AS_TENSOR(argv[3]);
    if (floor(AS_NUM(argv[5])) != AS_NUM(argv[5]) || AS_NUM(argv[5]) < 0 ||
        AS_NUM(argv[5]) > INT_MAX)
        vm_error(vm, "tensor.train_classifier_head label must be a non-negative integer.");
    int label = (int)AS_NUM(argv[5]);
    double lr = AS_NUM(argv[6]);

    if (f6_w->ndim != 2 || out_w->ndim != 2)
        vm_error(vm, "tensor.train_classifier_head weights must be matrices.");

    int hidden_count = f6_w->shape[0];
    int feature_count = f6_w->shape[1];
    int class_count = out_w->shape[0];

    if (out_w->shape[1] != hidden_count)
        vm_error(vm, "tensor.train_classifier_head output weight shape mismatch.");
    if (label >= class_count)
        vm_error(vm, "tensor.train_classifier_head label out of range.");

    // validate everything before allocating
    PiTensor *features = _tn_vectorArg(vm, argv[0], feature_count, "features");
    PiTensor *f6_b = _tn_vectorArg(vm, argv[2], hidden_count, "f6 bias");
    PiTensor *out_b = _tn_vectorArg(vm, argv[4], class_count, "output bias");

    double *hidden = malloc(sizeof(double) * (size_t)hidden_count);
    double *dhidden = calloc((size_t)hidden_count, sizeof(double));
    double *logits = malloc(sizeof(double) * (size_t)class_count);
    double *probs = malloc(sizeof(double) * (size_t)class_count);

    if (!hidden || !dhidden || !logits || !probs)
    {
        free(hidden);
        free(dhidden);
        free(logits);
        free(probs);
        vm_error(vm, "tensor.train_classifier_head allocation failed.");
    }

    for (int h = 0; h < hidden_count; h++)
    {
        double sum = tensor_getFlat(f6_b, h);
        for (int i = 0; i < feature_count; i++)
            sum += tensor_getFlat(features, i) * _tn_weight(f6_w, h, i);
        hidden[h] = tanh(sum);
    }

    double max_logit = 0.0;
    for (int o = 0; o < class_count; o++)
    {
        double sum = tensor_getFlat(out_b, o);
        for (int h = 0; h < hidden_count; h++)
            sum += hidden[h] * _tn_weight(out_w, o, h);

        logits[o] = sum;
        if (o == 0 || sum > max_logit)
            max_logit = sum;
    }

    double total = 0.0;
    for (int o = 0; o < class_count; o++)
    {
        probs[o] = exp(logits[o] - max_logit);
        total += probs[o];
    }

    for (int o = 0; o < class_count; o++)
        probs[o] /= total;

    double p = probs[label] < 1e-9 ? 1e-9 : probs[label];
    double loss = -log(p);

    for (int o = 0; o < class_count; o++)
    {
        double dlogit = probs[o] - (o == label ? 1.0 : 0.0);

        for (int h = 0; h < hidden_count; h++)
        {
            double old_weight = _tn_weight(out_w, o, h);
            dhidden[h] += dlogit * old_weight;
            _tn_setWeight(out_w, o, h, old_weight - lr * dlogit * hidden[h]);
        }

        tensor_setFlat(out_b, o, tensor_getFlat(out_b, o) - lr * dlogit);
    }

    for (int h = 0; h < hidden_count; h++)
    {
        double dz = dhidden[h] * (1.0 - hidden[h] * hidden[h]);

        for (int i = 0; i < feature_count; i++)
            _tn_setWeight(f6_w, h, i,
                          _tn_weight(f6_w, h, i) - lr * dz * tensor_getFlat(features, i));

        tensor_setFlat(f6_b, h, tensor_getFlat(f6_b, h) - lr * dz);
    }

    free(hidden);
    free(dhidden);
    free(logits);
    free(probs);

    return _tnu_scalar(vm, TN_FLOAT64, loss);
}

Value tn_relu(VM *vm, int argc, Value *argv)
{
    return _tn_elementwiseActivation(vm, argc, argv, 0);
}

Value tn_sigmoid(VM *vm, int argc, Value *argv)
{
    return _tn_elementwiseActivation(vm, argc, argv, 1);
}

Value tn_softmax(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.nn.softmax expects a tensor and optional dim.");
    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "dim");
    if (argc > 1 && _kw_get(kwargs, "dim", &(Value){0}))
        vm_error(vm, "tensor.nn.softmax dim was provided more than once.");

    PiTensor *src = AS_TENSOR(argv[0]);
    Value dim_value = argc > 1 ? argv[1] : NEW_NUM(-1);
    _kw_get(kwargs, "dim", &dim_value);
    if (!IS_NUM(dim_value) || floor(AS_NUM(dim_value)) != AS_NUM(dim_value) ||
        AS_NUM(dim_value) < INT_MIN || AS_NUM(dim_value) > INT_MAX)
        vm_error(vm, "tensor.nn.softmax dim must be an integer.");
    int dim = (int)AS_NUM(dim_value);
    if (dim < 0)
        dim += src->ndim;
    if (dim < 0 || dim >= src->ndim)
        vm_error(vm, "tensor.nn.softmax dim is out of range.");

    int axis_size = src->shape[dim];
    int outer = 1, inner = 1;
    for (int i = 0; i < dim; i++)
        outer *= src->shape[i];
    for (int i = dim + 1; i < src->ndim; i++)
        inner *= src->shape[i];
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(src->ndim, src->shape, TN_FLOAT64));
    for (int o = 0; o < outer; o++)
        for (int in = 0; in < inner; in++)
        {
            double maximum = -INFINITY;
            for (int a = 0; a < axis_size; a++)
            {
                int index = (o * axis_size + a) * inner + in;
                double value = tensor_getFlat(src, index);
                if (value > maximum)
                    maximum = value;
            }
            double total = 0.0;
            for (int a = 0; a < axis_size; a++)
            {
                int index = (o * axis_size + a) * inner + in;
                double value = exp(tensor_getFlat(src, index) - maximum);
                tensor_setFlat(result, index, value);
                total += value;
            }
            for (int a = 0; a < axis_size; a++)
            {
                int index = (o * axis_size + a) * inner + in;
                tensor_setFlat(result, index, tensor_getFlat(result, index) / total);
            }
        }
    return NEW_OBJ(result);
}
