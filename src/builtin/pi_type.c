#include <ctype.h>
#include <errno.h>
#include <math.h>

#include "pi_type.h"
#include "pi_builtin.h"
#include "../pi_object.h"

Value _pi_type(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[type] expects at least one argument.");

    char *type = type_name(argv[0]);
    return NEW_OBJ(new_pistring(strdup(type)));
}

Value pi_isNum(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[is_num] expects one argument.");

    return NEW_BOOL(IS_NUM(argv[0]));
}

Value pi_isStr(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[is_str] expects one argument.");

    return NEW_BOOL(IS_STRING(argv[0]));
}

Value pi_isBool(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[is_bool] expects one argument.");

    return NEW_BOOL(IS_BOOL(argv[0]));
}

Value pi_isList(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[is_list] expects one argument.");

    return NEW_BOOL(IS_LIST(argv[0]));
}

Value pi_isMap(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[is_map] expects one argument.");

    return NEW_BOOL(IS_MAP(argv[0]));
}

Value pi_num(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[num] expects one argument.");

    if (is_numeric(argv[0]))
        return NEW_NUM(as_number(argv[0]));

    vm_error(vm, "[num] argument is not numeric.");
    return NEW_NIL();
}

Value pi_str(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[str] expects one argument.");

    return NEW_OBJ(new_pistring(pi_displayString(vm, argv[0])));
}

Value pi_bool(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[bool] expects one argument.");

    return NEW_BOOL(as_bool(argv[0]));
}

Value tp_instanceof(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[instanceof] expects two arguments: a value and a type string.");

    if (!IS_STRING(argv[1]))
        vm_error(vm, "[instanceof] second argument must be a type string.");

    char *value_type_name = type_name(argv[0]);
    char *given_type_name = AS_CSTRING(argv[1]);

    return NEW_BOOL(strcmp(value_type_name, given_type_name) == 0);
}

Value tp_size(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[size] expects one argument.");

    Value arg = argv[0];

    if (IS_OBJ(arg))
    {
        Object *obj = AS_OBJ(arg);
        switch (obj->type)
        {
        case OBJ_STRING:
            return NEW_NUM((double)PISTR_SIZE(arg));
        case OBJ_LIST:
            return NEW_NUM((double)PILIST_SIZE(arg));
        case OBJ_MAP:
            return NEW_NUM((double)PIMAP_SIZE(arg));
        case OBJ_TENSOR:
            return NEW_NUM((double)AS_TENSOR(arg)->size);
        case OBJ_RANGE:
            return NEW_NUM((double)(((AS_RANGE(arg)->end - AS_RANGE(arg)->start) / AS_RANGE(arg)->step) + 1));
        default:
            // For unknown object layouts, report only the base object header size.
            return NEW_NUM((double)sizeof(Object));
        }
    }

    return NEW_NUM((double)VALUE_SIZE);
}

Value tp_nil(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[nil] expects one argument.");

    return NEW_BOOL(IS_NIL(argv[0]));
}

Value tp_int(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[int] expects one argument.");

    if (IS_NUM(argv[0]))
    {
        double value = AS_NUM(argv[0]);
        if (!isfinite(value))
            vm_error(vm, "[int] number must be finite.");
        return NEW_NUM(trunc(value));
    }
    else if (IS_STRING(argv[0]))
    {
        const char *text = AS_CSTRING(argv[0]);
        const char *cursor = text;
        while (isspace((unsigned char)*cursor))
            cursor++;
        if (*cursor == '+' || *cursor == '-')
            cursor++;
        if (!isdigit((unsigned char)*cursor))
            vm_error(vm, "[int] cannot parse string to integer.");
        while (isdigit((unsigned char)*cursor))
            cursor++;
        if (*cursor != '\0')
            vm_error(vm, "[int] cannot parse string to integer.");

        errno = 0;
        double value = strtod(text, NULL);
        if (errno == ERANGE || !isfinite(value))
            vm_error(vm, "[int] integer string is out of range.");
        return NEW_NUM(value);
    }

    vm_error(vm, "[int] argument must be a number or a string.");
    return NEW_NIL();
}

Value tp_float(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[float] expects one argument.");

    if (IS_NUM(argv[0]))
    {
        return argv[0];
    }
    else if (IS_STRING(argv[0]))
    {
        char *endptr;
        double val = strtod(AS_CSTRING(argv[0]), &endptr);

        if (*endptr != '\0')
            vm_error(vm, "[float] cannot parse string to float.");

        return NEW_NUM(val);
    }

    vm_error(vm, "[float] argument must be a number or a string.");
    return NEW_NIL();
}

Value tp_bool(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[bool] expects one argument.");

    return NEW_BOOL(as_bool(argv[0]));
}

Value pi_list(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[list] expects one argument.");

    Value arg = argv[0];
    if (!IS_OBJ(arg) || !is_iterable(AS_OBJ(arg)))
        vm_error(vm, "[list] argument is not iterable.");
    if (vm->sp > STACK_MAX - 3)
        vm_error(vm, "[list] stack overflow.");

    int base = vm->sp;
    vm->stack[vm->sp++] = arg;
    Value result = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    vm->stack[vm->sp++] = result;
    if (IS_LIST(arg))
    {
        List *original_items = AS_LIST(arg)->items;
        for (int i = 0; i < original_items->size; i++)
        {
            Value item = *(Value *)_list_getAt(original_items, i);
            _list_add(AS_CLIST(result), &item);
            if (!IS_NUM(item))
                AS_LIST(result)->is_numeric = FALSE;
        }
    }
    else
    {
        Value iterator = vm_newIterator(vm, arg);
        vm->stack[vm->sp++] = iterator;
        Value item;
        while (vm_iteratorNext(vm, AS_ITERATOR(iterator), NEW_NIL(), &item))
        {
            if (IS_OBJ(item)) add_obj(vm, AS_OBJ(item));
            _list_add(AS_CLIST(result), &item);
            if (!IS_NUM(item)) AS_LIST(result)->is_numeric = FALSE;
        }
    }
    while (vm->sp > base)
        vm->stack[--vm->sp] = NEW_NIL();
    return result;
}

Value tp_bytes(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[bytes] expects one argument.");

    Value arg = argv[0];
    List *byte_items = list_create(sizeof(Value));

    if (IS_STRING(arg))
    {
        PiString *pstr = AS_STRING(arg);
        for (size_t i = 0; i < pstr->length; i++)
        {
            Value byte_value = NEW_NUM((double)(unsigned char)pstr->chars[i]);
            _list_add(byte_items, &byte_value);
        }
    }
    else if (IS_LIST(arg))
    {
        PiList *plist = AS_LIST(arg);
        if (!plist->is_numeric)
            vm_error(vm, "[bytes] list argument must contain only numbers.");

        for (int i = 0; i < plist->items->size; i++)
        {
            Value *element = (Value *)_list_getAt(plist->items, i);
            Value value = *element;

            // Bytes are represented as numeric values, but must be exact integers in [0, 255].
            if (!IS_NUM(value) || AS_NUM(value) < 0 || AS_NUM(value) > 255 || AS_NUM(value) != (long)AS_NUM(value))
                vm_error(vm, "[bytes] list elements must be integers between 0 and 255.");

            _list_add(byte_items, &value);
        }
    }
    else
        vm_error(vm, "[bytes] argument must be a string or a list of numbers.");

    return NEW_OBJ(new_list(byte_items));
}

static BuiltinFunc type_funcs[] = {
    {"instanceof", tp_instanceof},
    {"size", tp_size},
    {"nil", tp_nil},
    {"int", tp_int},
    {"float", tp_float},
    {"bool", tp_bool},
    {"bytes", tp_bytes},
};

DEFINE_BUILTIN_MODULE(module_type, "type", type_funcs, NULL);
