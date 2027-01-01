// clang-format off
#ifndef SRC_PI_TENSOR_H
#define SRC_PI_TENSOR_H

#include "pi_object.h"

typedef enum
{
    TN_FLOAT32 = 0,
    TN_FLOAT64 = 1,
    TN_INT32 = 2,
    TN_INT64 = 3,
    TN_BOOL = 4,
    TN_FLOAT16 = 5,
    TN_INT8 = 6,
    TN_UINT8 = 7,
    TN_INT16 = 8,
} TensorType;

typedef struct PiTensor
{
    Object object; // Object header
    union
    {
        uint16_t *f16;   /* TN_FLOAT16 - IEEE 754 binary16                 */
        float   *f32;   /* TN_FLOAT32 - 32-bit IEEE float                  */
        double  *f64;   /* TN_FLOAT64 - 64-bit IEEE double                 */
        int8_t  *i8;    /* TN_INT8 - 8-bit signed integer                  */
        int32_t *i32;   /* TN_INT32   - 32-bit signed integer              */
        int16_t *i16;   /* TN_INT16 - 16-bit signed integer                */
        int64_t *i64;   /* TN_INT64   - 64-bit signed integer              */
        uint8_t *u8;    /* TN_UINT8, TN_BOOL (0 or 1) */
        void    *raw;   /* untyped pointer used for float casts in getFlat */

    } data; // union for different data types

    struct PiTensor *base; /* root owner if this is a view, else NULL */
    int64_t offset;        /* first element, in elements */

    TensorType type; // data type (e.g., float32, int64)
    int *shape;      // array of dimensions
    int *strides;    // steps in memory for each dimension
    int ndim;        // number of dimensions
    int size;        // total number of elements

    int current; // Iterator state along the first dimension

    uint8_t is_dense; // 1 if the tensor is dense (contiguous), 0 if sparse or view
    uint8_t is_view;  // 1 if the tensor is a view of another
    uint8_t print_full; // 1 for results of indexing or slicing

} PiTensor;

typedef struct
{
    PiTensor *tensor;
    double scalar;
} TensorBinaryOperand;

typedef enum
{
    TN_STATUS_OK,
    TN_STATUS_INVALID_OPERANDS,
    TN_STATUS_SHAPE_MISMATCH
} TensorStatus;

#define TENSOR_ROWS(t) ((t)->ndim >= 2 ? (t)->shape[0] : 0)
#define TENSOR_COLS(t) ((t)->ndim >= 2 ? (t)->shape[1] : 0)

Object *new_tensor(int ndim, int *shape, TensorType type);
Object *new_tensorUninit(int ndim, int *shape, TensorType type);
Object *new_tensorView(PiTensor *source, int ndim, const int *shape,
                       const int *strides, int64_t offset);
const char *tensor_typeName(TensorType type);
bool tensor_isFloatType(TensorType type);
bool tensor_isIntegerType(TensorType type);

double    tensor_get(PiTensor *tensor, int *indices);
void      tensor_set(PiTensor *tensor, int *indices, double value);
double    tensor_getFlat(PiTensor *tensor, int index);
void      tensor_setFlat(PiTensor *tensor, int index, double value);
void      tensor_iterReset(PiTensor *tensor);
bool      tensor_iterHasNext(PiTensor *tensor);
Value     tensor_iterNext(PiTensor *tensor);
bool      tensor_iterNextAt(VM *vm, PiTensor *tensor, size_t *index, Value *out);
bool      tensor_isTruthy(PiTensor *tensor);
bool      tensor_isScalar(PiTensor *tensor);
double    tensor_scalarValue(PiTensor *tensor);
Object   *tensor_copy(PiTensor *tensor);
size_t    tensor_gcBytes(PiTensor *tensor);
PiTensor *tensor_gcBase(PiTensor *tensor);
void      tensor_destroy(PiTensor *tensor);

bool  tensor_equals(PiTensor *left, PiTensor *right);
int   tensor_compare(PiTensor *left, PiTensor *right);
char *tensor_format(PiTensor *tensor);

PiTensor *tensor_scalarBinary(PiTensor *tensor, double scalar, int op,
                              bool scalar_left);
TensorStatus tensor_broadcastBinary(PiTensor *left, PiTensor *right, int op,
                                    PiTensor **result);
TensorStatus tensor_compareBinary(TensorBinaryOperand left,
                                  TensorBinaryOperand right, int op,
                                  PiTensor **result);
TensorStatus tensor_maskBinary(TensorBinaryOperand left,
                               TensorBinaryOperand right, int op,
                               PiTensor **result);
Value tensor_getIndexed(VM *vm, PiTensor *tensor, int index_count, Value *indices);
void  tensor_setIndexed(VM *vm, PiTensor *tensor, int index_count,
                       Value *indices, Value value);

#endif
