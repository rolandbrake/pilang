#ifndef PILANG_TENSOR_TN_CREATE_H
#define PILANG_TENSOR_TN_CREATE_H

#include "pi_tensor.h"

Value tn_zeros(VM *vm, int argc, Value *argv);
Value tn_ones(VM *vm, int argc, Value *argv);
Value tn_eye(VM *vm, int argc, Value *argv);
Value tn_full(VM *vm, int argc, Value *argv);
Value tn_arange(VM *vm, int argc, Value *argv);
Value tn_linspace(VM *vm, int argc, Value *argv);
Value tn_tensor(VM *vm, int argc, Value *argv);

// TODO: Implement these functions later
// Value tn_zerosLike(VM *vm, int argc, Value *argv);
// Value tn_onesLike(VM *vm, int argc, Value *argv);
// Value tn_fullLike(VM *vm, int argc, Value *argv);

#endif
