#ifndef PILANG_TENSOR_TN_TYPE_H
#define PILANG_TENSOR_TN_TYPE_H

#include "../../src/pi_tensor.h"

Value tn_to(VM *vm, int argc, Value *argv);
Value tn_dtype(VM *vm, int argc, Value *argv);
Value tn_isFloat(VM *vm, int argc, Value *argv);
Value tn_isInteger(VM *vm, int argc, Value *argv);
Value tn_isBool(VM *vm, int argc, Value *argv);
Value tn_float16(VM *vm, int argc, Value *argv);
Value tn_float32(VM *vm, int argc, Value *argv);
Value tn_float64(VM *vm, int argc, Value *argv);
Value tn_int8(VM *vm, int argc, Value *argv);
Value tn_uint8(VM *vm, int argc, Value *argv);
Value tn_int16(VM *vm, int argc, Value *argv);
Value tn_int32(VM *vm, int argc, Value *argv);
Value tn_int64(VM *vm, int argc, Value *argv);
Value tn_bool(VM *vm, int argc, Value *argv);

#endif
