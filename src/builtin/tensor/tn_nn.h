#ifndef PILANG_TENSOR_TN_NN_H
#define PILANG_TENSOR_TN_NN_H

#include "pi_tensor.h"

Value tn_linear(VM *vm, int argc, Value *argv);
Value tn_conv2d(VM *vm, int argc, Value *argv);
Value tn_avgpool2d(VM *vm, int argc, Value *argv);
Value tn_maxpool2d(VM *vm, int argc, Value *argv);
Value tn_dense(VM *vm, int argc, Value *argv);
Value tn_trainClassifierHead(VM *vm, int argc, Value *argv);
Value tn_relu(VM *vm, int argc, Value *argv);
Value tn_sigmoid(VM *vm, int argc, Value *argv);
Value tn_softmax(VM *vm, int argc, Value *argv);

#endif
