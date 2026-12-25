#ifndef PILANG_TENSOR_TN_MATH_H
#define PILANG_TENSOR_TN_MATH_H

#include "pi_tensor.h"

/* Applies `fn` to every element. Integer and bool tensors give float64 results
   unless keep_dtype is set. Shared by the math and tensor modules. */
Value tn_mapUnary(VM *vm, PiTensor *source, double (*fn)(double), bool keep_dtype);

Value tn_add(VM *vm, int argc, Value *argv);
Value tn_sub(VM *vm, int argc, Value *argv);
Value tn_mult(VM *vm, int argc, Value *argv);
Value tn_div(VM *vm, int argc, Value *argv);
Value tn_pow(VM *vm, int argc, Value *argv);
Value tn_neg(VM *vm, int argc, Value *argv);
Value tn_exp(VM *vm, int argc, Value *argv);
Value tn_log(VM *vm, int argc, Value *argv);
Value tn_sqrt(VM *vm, int argc, Value *argv);
Value tn_abs(VM *vm, int argc, Value *argv);
Value tn_sign(VM *vm, int argc, Value *argv);
Value tn_apply(VM *vm, int argc, Value *argv);
Value tn_clip(VM *vm, int argc, Value *argv);
Value tn_map(VM *vm, int argc, Value *argv);
Value tn_maximum(VM *vm, int argc, Value *argv);
Value tn_minimum(VM *vm, int argc, Value *argv);
Value tn_where(VM *vm, int argc, Value *argv);
Value tn_eq(VM *vm, int argc, Value *argv);
Value tn_lt(VM *vm, int argc, Value *argv);
Value tn_le(VM *vm, int argc, Value *argv);
Value tn_gt(VM *vm, int argc, Value *argv);
Value tn_ge(VM *vm, int argc, Value *argv);
Value tn_addOp(VM *vm, int argc, Value *argv);
Value tn_subOp(VM *vm, int argc, Value *argv);
Value tn_divOp(VM *vm, int argc, Value *argv);
Value tn_matmult(VM *vm, int argc, Value *argv);
Value tn_dot(VM *vm, int argc, Value *argv);
Value tn_cross(VM *vm, int argc, Value *argv);
Value tn_outer(VM *vm, int argc, Value *argv);
Value tn_trace(VM *vm, int argc, Value *argv);

#endif