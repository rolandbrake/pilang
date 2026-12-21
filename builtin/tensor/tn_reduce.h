#ifndef PILANG_TENSOR_TN_REDUCE_H
#define PILANG_TENSOR_TN_REDUCE_H

#include "pi_tensor.h"

Value tn_sum(VM *vm, int argc, Value *argv);
Value tn_mean(VM *vm, int argc, Value *argv);
Value tn_min(VM *vm, int argc, Value *argv);
Value tn_max(VM *vm, int argc, Value *argv);
Value tn_prod(VM *vm, int argc, Value *argv);
Value tn_argmax(VM *vm, int argc, Value *argv);
Value tn_argmin(VM *vm, int argc, Value *argv);
Value tn_any(VM *vm, int argc, Value *argv);
Value tn_all(VM *vm, int argc, Value *argv);
Value tn_reduce(VM *vm, int argc, Value *argv);
Value tn_var(VM *vm, int argc, Value *argv);
Value tn_std(VM *vm, int argc, Value *argv);
Value tn_median(VM *vm, int argc, Value *argv);
Value tn_cumsum(VM *vm, int argc, Value *argv);

#endif
