#ifndef PILANG_TENSOR_TN_STATS_H
#define PILANG_TENSOR_TN_STATS_H

#include "pi_tensor.h"

Value tn_percentile(VM *vm, int argc, Value *argv);
Value tn_mode(VM *vm, int argc, Value *argv);
Value tn_cov(VM *vm, int argc, Value *argv);
Value tn_corrcoef(VM *vm, int argc, Value *argv);
Value tn_covariance(VM *vm, int argc, Value *argv);
Value tn_correlation(VM *vm, int argc, Value *argv);
Value tn_zscore(VM *vm, int argc, Value *argv);

#endif
