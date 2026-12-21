#ifndef PILANG_TENSOR_TN_RANDOM_H
#define PILANG_TENSOR_TN_RANDOM_H

#include "pi_tensor.h"

Value tn_seed(VM *vm, int argc, Value *argv);
Value tn_rand(VM *vm, int argc, Value *argv);
Value tn_randn(VM *vm, int argc, Value *argv);
Value tn_randint(VM *vm, int argc, Value *argv);
Value tn_shuffle(VM *vm, int argc, Value *argv);
Value tn_permutation(VM *vm, int argc, Value *argv);
Value tn_choice(VM *vm, int argc, Value *argv);

#endif
