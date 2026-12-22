#ifndef PILANG_TENSOR_TN_LINALG_H
#define PILANG_TENSOR_TN_LINALG_H

#include "pi_tensor.h"

Value tn_solve(VM *vm, int argc, Value *argv);
Value tn_inv(VM *vm, int argc, Value *argv);
Value tn_det(VM *vm, int argc, Value *argv);
Value tn_lu(VM *vm, int argc, Value *argv);
Value tn_qr(VM *vm, int argc, Value *argv);
Value tn_svd(VM *vm, int argc, Value *argv);
Value tn_eig(VM *vm, int argc, Value *argv);
Value tn_norm(VM *vm, int argc, Value *argv);
Value tn_rank(VM *vm, int argc, Value *argv);
Value tn_pinv(VM *vm, int argc, Value *argv);
Value tn_cholesky(VM *vm, int argc, Value *argv);
Value tn_lstsq(VM *vm, int argc, Value *argv);

#endif
