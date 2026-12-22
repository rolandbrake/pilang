#include "tn_type.h"

#include <string.h>

#include "pi_tensor.h"
#include "../../src/pi_vm.h"

static PiTensor *_tn_typeTensor(VM *vm, int argc, Value *argv, const char *name)
{
    if (argc != 1 || !IS_TENSOR(argv[0]))
        vm_errorf(vm, "tensor.%s expects a tensor.", name);
    return AS_TENSOR(argv[0]);
}

static Value _tn_cast(VM *vm, PiTensor *source, TensorType type)
{
    PiTensor *result = (PiTensor *)add_obj(
        vm, new_tensorUninit(source->ndim, source->shape, type));
    for (int i = 0; i < source->size; i++)
        tensor_setFlat(result, i, tensor_getFlat(source, i));
    return NEW_OBJ(result);
}

Value tn_to(VM *vm, int argc, Value *argv)
{
    if (argc != 2 || !IS_TENSOR(argv[0]))
        vm_error(vm, "tensor.to expects a tensor and a dtype.");
    return _tn_cast(vm, AS_TENSOR(argv[0]), tn_dtypeFromValue(vm, argv[1]));
}

Value tn_dtype(VM *vm, int argc, Value *argv)
{
    PiTensor *tensor = _tn_typeTensor(vm, argc, argv, "dtype");
    return NEW_OBJ(add_obj(vm, new_pistring(strdup(tensor_typeName(tensor->type)))));
}

Value tn_isFloat(VM *vm, int argc, Value *argv)
{
    return NEW_BOOL(tensor_isFloatType(_tn_typeTensor(vm, argc, argv, "is_float")->type));
}


Value tn_isInteger(VM *vm, int argc, Value *argv)
{
    return NEW_BOOL(tensor_isIntegerType(_tn_typeTensor(vm, argc, argv, "is_integer")->type));
}

Value tn_isBool(VM *vm, int argc, Value *argv)
{
    return NEW_BOOL(_tn_typeTensor(vm, argc, argv, "is_bool")->type == TN_BOOL);
}

static Value _tn_namedCast(VM *vm, int argc, Value *argv, TensorType type,
                           const char *name)
{
    return _tn_cast(vm, _tn_typeTensor(vm, argc, argv, name), type);
}

Value tn_float16(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_FLOAT16, "float16"); }
Value tn_float32(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_FLOAT32, "float32"); }
Value tn_float64(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_FLOAT64, "float64"); }
Value tn_int8(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_INT8, "int8"); }
Value tn_uint8(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_UINT8, "uint8"); }
Value tn_int16(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_INT16, "int16"); }
Value tn_int32(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_INT32, "int32"); }
Value tn_int64(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_INT64, "int64"); }
Value tn_bool(VM *vm, int argc, Value *argv) { return _tn_namedCast(vm, argc, argv, TN_BOOL, "bool"); }
