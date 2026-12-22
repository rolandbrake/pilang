#include "pi_tensor.h"
#include "tn_shape.h"
#include "tn_math.h"
#include "tn_nn.h"
#include "tn_random.h"
#include "tn_linalg.h"
#include "tn_reduce.h"
#include "tn_stats.h"
#include "tn_type.h"

#include <math.h>

#include "../pi_builtin.h"
#include "../../src/pi_vm.h"

// clang-format off
TensorType tn_dtypeFromValue(VM *vm, Value value)
{
    if (!IS_NUM(value) || !isfinite(AS_NUM(value)) ||
        floor(AS_NUM(value)) != AS_NUM(value) ||
        AS_NUM(value) < TN_FLOAT32 || AS_NUM(value) > TN_INT16)
        vm_error(vm, "dtype must be a tensor dtype constant.");
    return (TensorType)AS_NUM(value);
}

static BuiltinFunc tensor_funcs[] = {
    {"zeros", tn_zeros},
    {"ones", tn_ones},
    {"eye", tn_eye},
    {"full", tn_full},
    {"arange", tn_arange},
    {"linspace", tn_linspace},
    {"tensor", tn_tensor},
    {"shape", tn_shape},
    {"ndim", tn_ndim},
    {"size", tn_size},
    {"item", tn_item},
    {"tolist", tn_tolist},
    {"reshape", tn_reshape},
    {"flatten", tn_flatten},
    {"tran", tn_tran},
    {"permute", tn_permute},
    {"squeeze", tn_squeeze},
    {"expand_dims", tn_expandDims},
    {"slice", tn_slice},
    {"concat", tn_concat},
    {"stack", tn_stack},
    {"split", tn_split},
    {"is_tensor", tn_isTensor},
    {"is_scalar", tn_isScalar},
    {"is_vector", tn_isVector},
    {"is_matrix", tn_isMatrix},
    {"add", tn_addOp},
    {"sub", tn_subOp},
    {"mult", tn_mult},
    {"div", tn_divOp},
    {"pow", tn_pow},
    {"neg", tn_neg},
    {"exp", tn_exp},
    {"log", tn_log},
    {"sqrt", tn_sqrt},
    {"abs", tn_abs},
    {"sign", tn_sign},
    {"clip", tn_clip},
    {"map", tn_map},
    {"maximum", tn_maximum},
    {"minimum", tn_minimum},
    {"where", tn_where},
    {"eq", tn_eq},
    {"lt", tn_lt},
    {"le", tn_le},
    {"gt", tn_gt},
    {"ge", tn_ge},
    {"sum", tn_sum},
    {"mean", tn_mean},
    {"min", tn_min},
    {"max", tn_max},
    {"prod", tn_prod},
    {"argmax", tn_argmax},
    {"argmin", tn_argmin},
    {"any", tn_any},
    {"all", tn_all},
    {"reduce", tn_reduce},
    {"variance", tn_var},
    {"std", tn_std},
    {"median", tn_median},
    {"cumsum", tn_cumsum},
    {"to", tn_to},
    {"dtype", tn_dtype},
    {"is_float", tn_isFloat},
    {"is_integer", tn_isInteger},
    {"is_bool", tn_isBool},
};

static BuiltinConst tensor_consts[] = {
    {"float16", NEW_NUM(TN_FLOAT16)},
    {"float32", NEW_NUM(TN_FLOAT32)},
    {"float64", NEW_NUM(TN_FLOAT64)},
    {"int8", NEW_NUM(TN_INT8)},
    {"uint8", NEW_NUM(TN_UINT8)},
    {"int16", NEW_NUM(TN_INT16)},
    {"int32", NEW_NUM(TN_INT32)},
    {"int64", NEW_NUM(TN_INT64)},
    {"bool", NEW_NUM(TN_BOOL)},
    {"half", NEW_NUM(TN_FLOAT16)},
    {"float", NEW_NUM(TN_FLOAT32)},
    {"double", NEW_NUM(TN_FLOAT64)},
    {"byte", NEW_NUM(TN_UINT8)},
    {"short", NEW_NUM(TN_INT16)},
    {"int", NEW_NUM(TN_INT32)},
    {"long", NEW_NUM(TN_INT64)},
};

static BuiltinFunc tensor_type_funcs[] = {
    {"to", tn_to}, 
    {"dtype", tn_dtype},
    {"is_float", tn_isFloat}, 
    {"is_integer", tn_isInteger},
    {"is_bool", tn_isBool},
};

static BuiltinFunc tensor_nn_funcs[] = {
    {"linear", tn_linear},
    {"conv2d", tn_conv2d},
    {"avgpool2d", tn_avgpool2d},
    {"maxpool2d", tn_maxpool2d},
    {"dense", tn_dense},
    {"train_classifierHead", tn_trainClassifierHead},
    {"relu", tn_relu},
    {"sigmoid", tn_sigmoid},
    {"softmax", tn_softmax},
};

static BuiltinFunc tensor_math_funcs[] = {
    {"matmult", tn_matmult},
    {"dot", tn_dot},
    {"cross", tn_cross},
    {"outer", tn_outer},
    {"trace", tn_trace},
};

static BuiltinFunc tensor_random_funcs[] = {
    {"seed", tn_seed},
    {"rand", tn_rand},
    {"randn", tn_randn},
    {"randint", tn_randint},
    {"shuffle", tn_shuffle},
    {"permutation", tn_permutation},
    {"choice", tn_choice},
};

static BuiltinFunc tensor_linalg_funcs[] = {
    {"solve", tn_solve},
    {"inv", tn_inv},
    {"det", tn_det},
    {"lu", tn_lu},
    {"qr", tn_qr},
    {"svd", tn_svd},
    {"eig", tn_eig},
    {"norm", tn_norm},
    {"rank", tn_rank},
    {"pinv", tn_pinv},
    {"cholesky", tn_cholesky},
    {"lstsq", tn_lstsq},
};

static BuiltinFunc tensor_stats_funcs[] = {
    {"percentile", tn_percentile},
    {"mode", tn_mode},
    {"cov", tn_cov},
    {"corrcoef", tn_corrcoef},
    {"zscore", tn_zscore},
};

DEFINE_BUILTIN_MODULE(module_tensor, "tensor", tensor_funcs, tensor_consts);
DEFINE_BUILTIN_MODULE(module_tensorNN, "tensor.nn", tensor_nn_funcs, NULL);
DEFINE_BUILTIN_MODULE(module_tensorMath, "tensor.math", tensor_math_funcs, NULL);
DEFINE_BUILTIN_MODULE(module_tensorRandom, "tensor.random", tensor_random_funcs, NULL);
DEFINE_BUILTIN_MODULE(module_tensorLinalg, "tensor.linalg", tensor_linalg_funcs, NULL);
DEFINE_BUILTIN_MODULE(module_tensorStats, "tensor.stats", tensor_stats_funcs, NULL);
DEFINE_BUILTIN_MODULE(module_tensorType, "tensor.type", tensor_type_funcs, tensor_consts);
