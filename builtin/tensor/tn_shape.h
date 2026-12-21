#ifndef PILANG_TENSOR_TN_SHAPE_H
#define PILANG_TENSOR_TN_SHAPE_H

#include "pi_tensor.h"

Value tn_shape(VM *vm, int argc, Value *argv);
Value tn_ndim(VM *vm, int argc, Value *argv);
Value tn_size(VM *vm, int argc, Value *argv);
Value tn_item(VM *vm, int argc, Value *argv);
Value tn_tolist(VM *vm, int argc, Value *argv);
Value tn_reshape(VM *vm, int argc, Value *argv);
Value tn_flatten(VM *vm, int argc, Value *argv);
Value tn_tran(VM *vm, int argc, Value *argv);
Value tn_permute(VM *vm, int argc, Value *argv);
Value tn_squeeze(VM *vm, int argc, Value *argv);
Value tn_expandDims(VM *vm, int argc, Value *argv);
Value tn_slice(VM *vm, int argc, Value *argv);
Value tn_concat(VM *vm, int argc, Value *argv);
Value tn_stack(VM *vm, int argc, Value *argv);
Value tn_split(VM *vm, int argc, Value *argv);
Value tn_isTensor(VM *vm, int argc, Value *argv);
Value tn_isScalar(VM *vm, int argc, Value *argv);
Value tn_isVector(VM *vm, int argc, Value *argv);
Value tn_isMatrix(VM *vm, int argc, Value *argv);

#endif