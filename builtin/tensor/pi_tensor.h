#ifndef PILANG_TENSOR_PI_TENSOR_H
#define PILANG_TENSOR_PI_TENSOR_H

#include "../../src/pi_tensor.h"
#include "tn_create.h"
#include "tn_shape.h"
#include "tn_math.h"
#include "tn_nn.h"
#include "tn_random.h"
#include "tn_linalg.h"
#include "tn_reduce.h"
#include "tn_stats.h"
#include "tn_type.h"

TensorType tn_dtypeFromValue(VM *vm, Value value);


#endif
