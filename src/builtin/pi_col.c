#include <stdlib.h>
#include <time.h>
#include <limits.h>
#include <math.h>
#include <string.h>

#include "pi_col.h"
#include "../pi_list.h"
#include "../pi_func.h"
#include "pi_builtin.h"
#include "pi_kwargs.h"

static int _compare(const void *a, const void *b)
{
    const Value *va = (const Value *)a;
    const Value *vb = (const Value *)b;

    if (IS_NUM(*va) && IS_NUM(*vb))
    {
        double left = AS_NUM(*va);
        double right = AS_NUM(*vb);
        if (isnan(left) || isnan(right))
            return isnan(left) ? (isnan(right) ? 0 : 1) : -1;
        return (left > right) - (left < right);
    }

    else if (IS_STRING(*va) && IS_STRING(*vb))
        return strcmp(AS_CSTRING(*va), AS_CSTRING(*vb));

    return 0;
}

Value pi_pop(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[pop] expects at least one argument.");

    Value arg = argv[0];

    if (IS_LIST(arg))
    {
        List *list = AS_CLIST(arg);
        if (list->size == 0)
            vm_error(vm, "[pop] Cannot pop from an empty list.");
        return *(Value *)list_pop(list);
    }
    else if (IS_STRING(arg))
    {

        PiString *str = ((PiString *)AS_OBJ(arg));
        int len = str->length;
        if (len == 0)
            vm_error(vm, "[pop] Cannot pop from an empty string.");

        char ch[2] = {str->chars[len - 1], '\0'};

        // Mutates the original string and returns the removed character.
        str->length -= 1;
        str->chars[len - 1] = '\0';
        str->hash = string_hash(str->chars, str->length);

        return NEW_OBJ(new_pistring(strdup(ch)));
    }
    else
        vm_error(vm, "[pop] Argument must be a list or a string.");

    return NEW_NIL();
}

Value pi_push(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[push] expects at least two arguments.");

    Value target = argv[0];

    if (IS_LIST(target))
    {
        List *list = AS_CLIST(target);
        for (int i = 1; i < argc; i++)
            _list_add(list, &argv[i]);

        return NEW_NUM(list->size);
    }
    else if (IS_STRING(target))
    {
        PiString *str = (PiString *)AS_OBJ(target);

        for (int i = 1; i < argc; i++)
        {
            if (!IS_STRING(argv[i]))
                vm_error(vm, "[push] When pushing to a string, all values must be strings.");

            PiString *_arg = (PiString *)AS_OBJ(argv[i]);
            if (_arg->length != 1)
                vm_error(vm, "[push] Only single-character strings can be pushed to a string.");

            char ch = _arg->chars[0];
            str->chars = realloc(str->chars, str->length + 2);
            str->chars[str->length] = ch;
            str->length += 1;
            str->chars[str->length] = '\0';
            str->hash = (str->hash ^ (unsigned char)ch) * FNV_PRIME;
        }

        return NEW_NUM(str->length);
    }
    else
        vm_error(vm, "[push] First argument must be a list or a string.");

    return NEW_NIL();
}

Value pi_empty(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[empty] expects at least one argument.");

    Value arg = argv[0];

    if (IS_LIST(arg))
    {
        List *list = AS_CLIST(arg);
        return NEW_BOOL(list->size == 0);
    }
    else if (IS_STRING(arg))
    {
        PiString *str = (PiString *)AS_OBJ(arg);
        return NEW_BOOL(str->length == 0);
    }
    else if (IS_MAP(arg))
    {
        PiMap *map = AS_MAP(arg);
        return NEW_BOOL(map->table->size == 0);
    }
    else if (IS_SET(arg))
    {
        PiSet *set = AS_SET(arg);
        return NEW_BOOL(set_size(set) == 0);
    }
    else
        vm_error(vm, "[empty] Argument must be a list, string, map, or set.");

    return NEW_NIL();
}

Value pi_insert(VM *vm, int argc, Value *argv)
{
    if (argc < 3)
        vm_error(vm, "[insert] expects 3 arguments at least: collection, index, value.");

    Value collection = argv[0];
    Value _index = argv[1];
    Value value = argv[2];

    if (!IS_NUM(_index))
        vm_error(vm, "[insert] index must be a number.");

    int index = as_number(_index);

    if (IS_LIST(collection))
    {
        List *list = AS_CLIST(collection);
        if (index < 0 || index > list->size)
            vm_error(vm, "[insert] Index out of bounds for list.");

        list_addAt(list, index, &value);
        return collection;
    }
    else if (IS_STRING(collection))
    {
        PiString *str = AS_STRING(collection);

        char *_str = as_string(value);

        index = get_index(index, str->length);

        int new_len = str->length + strlen(_str);
        char *new_chars = malloc(new_len + 1);

        memcpy(new_chars, str->chars, index);

        for (int i = 0; i < strlen(_str); i++)
            new_chars[index + i] = _str[i];

        memcpy(new_chars + index + strlen(_str), str->chars + index, str->length - index);
        new_chars[new_len] = '\0';

        free(str->chars);
        str->chars = new_chars;
        str->length = new_len;
        str->hash = string_hash(str->chars, str->length);
        free(_str);

        return collection;
    }

    vm_error(vm, "[insert] First argument must be a list or string.");
    return NEW_NIL();
}

Value pi_remove(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[remove] expects two arguments at least: collection and index.");

    Value collection = argv[0];
    Value _index = argv[1];

    if ((IS_LIST(collection) || IS_STRING(collection)) && !IS_NUM(_index))
        vm_error(vm, "[remove] index must be a number.");

    if (IS_LIST(collection))
    {
        int index = as_number(_index);
        List *list = AS_CLIST(collection);
        return *(Value *)list_remove(list, index);
    }

    else if (IS_STRING(collection))
    {
        int index = as_number(_index);
        PiString *str = AS_STRING(collection);

        index = get_index(index, str->length);

        char removed = str->chars[index];

        char ch[2] = {removed, '\0'};
        Value removed_val = NEW_OBJ(new_pistring(strdup(ch)));

        // Move the terminator too, so the buffer stays null-terminated.
        memmove(&str->chars[index], &str->chars[index + 1], str->length - index);
        str->length--;
        str->chars[str->length] = '\0';
        str->hash = string_hash(str->chars, str->length);

        return removed_val;
    }
    else if (IS_MAP(collection))
    {
        PiMap *map = AS_MAP(collection);
        char *key = as_string(argv[1]);
        ht_delete(map->table, key);
        free(key);
        return collection;
    }
    else if (IS_SET(collection))
    {
        PiSet *set = AS_SET(collection);
        set_remove(set, argv[1]);
        return collection;
    }

    vm_error(vm, "[remove] First argument must be a list or string or set.");

    return NEW_NIL();
}

Value pi_slice(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[slice] expects at least 2 arguments: start, end [, step].");

    Value start = argv[0];
    Value end = argv[1];
    Value step = argc >= 3 ? argv[2] : NEW_NUM(1.0);

    if (!IS_NUM(start) || !IS_NUM(end))
        vm_error(vm, "[slice] start and end must be numbers.");

    if (!IS_NUM(step))
        vm_error(vm, "[slice] step must be a number.");

    if (as_number(step) == 0.0)
        vm_error(vm, "[slice] step cannot be zero.");

    return NEW_OBJ(add_obj(vm, new_slice(as_number(start),
                                         as_number(end),
                                         as_number(step))));
}

Value pi_len(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[len] expects at least one argument.");

    Value arg = argv[0];
    if (!IS_OBJ(arg))
        vm_error(vm, "[len] argument must be a list, string, map, set, tuple, or tensor.");

    switch (OBJ_TYPE(arg))
    {
    case OBJ_LIST:
        return NEW_NUM(AS_CLIST(arg)->size);
    case OBJ_STRING:
        return NEW_NUM(AS_STRING(arg)->length);
    case OBJ_MAP:
        return NEW_NUM(AS_CMAP(arg)->size);
    case OBJ_SET:
        return NEW_NUM(set_size(AS_SET(arg)));
    case OBJ_TUPLE:
        return NEW_NUM(AS_TUPLE(arg)->items->size);
    case OBJ_TENSOR:
        return NEW_NUM(AS_TENSOR(arg)->ndim == 0 ? 0 : AS_TENSOR(arg)->shape[0]);
    default:
        return NEW_NIL();
    }
}

Value pi_range(VM *vm, int argc, Value *argv)
{
    double start = 0;
    double end = 0;
    double step = 1;

    if (argc == 1)
    {

        if (!IS_NUM(argv[0]))
            vm_error(vm, "[range] Expected a number as the end value.");
        end = AS_NUM(argv[0]);
    }
    else if (argc == 2)
    {

        if (!IS_NUM(argv[0]) || !IS_NUM(argv[1]))
            vm_error(vm, "[range] Expected numbers for start and end values.");

        start = AS_NUM(argv[0]);
        end = AS_NUM(argv[1]);
    }
    else if (argc >= 3)
    {

        if (!IS_NUM(argv[0]) || !IS_NUM(argv[1]) || !IS_NUM(argv[2]))
            vm_error(vm, "[range] Expected numbers for start, end, and step values.");

        start = AS_NUM(argv[0]);
        end = AS_NUM(argv[1]);
        step = AS_NUM(argv[2]);
        if (step == 0)
            vm_error(vm, "[range] Step cannot be zero.");
    }
    else
        vm_error(vm, "[range] Expected 1 to 3 arguments.");

    Object *range_obj = new_range(start, end, step);
    return NEW_OBJ(range_obj);
}

Value pi_peek(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[peek] expects at least one argument.");

    Value arg = argv[0];

    if (IS_LIST(arg))
    {
        List *list = AS_CLIST(arg);
        if (list->size == 0)
            vm_error(vm, "[peek] Cannot peek from an empty list.");
        return *(Value *)_list_getAt(list, list->size - 1);
    }
    else if (IS_STRING(arg))
    {
        PiString *str = (PiString *)AS_OBJ(arg);
        int len = str->length;
        if (len == 0)
            vm_error(vm, "[peek] Cannot peek from an empty string.");

        char ch[2] = {str->chars[len - 1], '\0'};
        return NEW_OBJ(new_pistring(strdup(ch)));
    }

    vm_error(vm, "[peek] Argument must be a list or a string.");
    return NEW_NIL();
}

Value pi_union(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[union] expects at least two sets.");

    for (int i = 0; i < argc; i++)
    {
        if (!IS_SET(argv[i]))
            vm_error(vm, "[union] all arguments must be sets.");
    }

    PiSet *result = (PiSet *)new_set();

    for (int i = 0; i < argc; i++)
    {
        PiSet *set = AS_SET(argv[i]);
        for (int j = 0; j < set_size(set); j++)
            set_add(result, set_get(set, j));
    }

    return NEW_OBJ((Object *)result);
}

Value pi_intersection(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[intersection] expects at least two sets.");

    for (int i = 0; i < argc; i++)
    {
        if (!IS_SET(argv[i]))
            vm_error(vm, "[intersection] all arguments must be sets.");
    }

    PiSet *first = AS_SET(argv[0]);
    PiSet *result = (PiSet *)new_set();

    for (int i = 0; i < set_size(first); i++)
    {
        Value value = set_get(first, i);
        bool present = TRUE;
        for (int i = 1; i < argc; i++)
        {
            if (!set_has(AS_SET(argv[i]), value))
            {
                present = FALSE;
                break;
            }
        }
        if (present)
            set_add(result, value);
    }

    return NEW_OBJ((Object *)result);
}

Value pi_difference(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[difference] expects two sets.");

    if (!IS_SET(argv[0]) || !IS_SET(argv[1]))
        vm_error(vm, "[difference] both arguments must be sets.");

    PiSet *s1 = AS_SET(argv[0]);
    PiSet *s2 = AS_SET(argv[1]);

    PiSet *result = (PiSet *)new_set();
    for (int i = 0; i < set_size(s1); i++)
    {
        Value value = set_get(s1, i);
        if (!set_has(s2, value))
            set_add(result, value);
    }

    return NEW_OBJ((Object *)result);
}

Value pi_symmetricDiff(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[s_diff] expects two sets.");

    if (!IS_SET(argv[0]) || !IS_SET(argv[1]))
        vm_error(vm, "[s_diff] both arguments must be sets.");

    PiSet *s1 = AS_SET(argv[0]);
    PiSet *s2 = AS_SET(argv[1]);

    PiSet *result = (PiSet *)new_set();

    // Elements in s1 but not s2
    for (int i = 0; i < set_size(s1); i++)
    {
        Value value = set_get(s1, i);
        if (!set_has(s2, value))
            set_add(result, value);
    }

    // Elements in s2 but not s1
    for (int i = 0; i < set_size(s2); i++)
    {
        Value value = set_get(s2, i);
        if (!set_has(s1, value))
            set_add(result, value);
    }

    return NEW_OBJ((Object *)result);
}

Value pi_issubset(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[issubset] expects two sets.");

    if (!IS_SET(argv[0]) || !IS_SET(argv[1]))
        vm_error(vm, "[issubset] both arguments must be sets.");

    PiSet *s1 = AS_SET(argv[0]);
    PiSet *s2 = AS_SET(argv[1]);

    for (int i = 0; i < set_size(s1); i++)
    {
        if (!set_has(s2, set_get(s1, i)))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

Value pi_issuperset(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[issuperset] expects two sets.");

    if (!IS_SET(argv[0]) || !IS_SET(argv[1]))
        vm_error(vm, "[issuperset] both arguments must be sets.");

    PiSet *s1 = AS_SET(argv[0]);
    PiSet *s2 = AS_SET(argv[1]);

    for (int i = 0; i < set_size(s2); i++)
    {
        if (!set_has(s1, set_get(s2, i)))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

Value pi_isdisjoint(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[isdisjoint] expects two sets.");

    if (!IS_SET(argv[0]) || !IS_SET(argv[1]))
        vm_error(vm, "[isdisjoint] both arguments must be sets.");

    PiSet *s1 = AS_SET(argv[0]);
    PiSet *s2 = AS_SET(argv[1]);

    for (int i = 0; i < set_size(s1); i++)
    {
        if (set_has(s2, set_get(s1, i)))
            return NEW_BOOL(FALSE);
    }

    return NEW_BOOL(TRUE);
}

Value _pi_set(VM *vm, int argc, Value *argv)
{
    if (argc >= 1 && !IS_COLLECTION(argv[0]))
        vm_error(vm, "[set] expects one argument: an iterable.");

    PiSet *result = (PiSet *)new_set();

    if (argc >= 1)
    {
        Value iterable = argv[0];
        if (IS_LIST(iterable))
        {
            PiList *list = AS_LIST(iterable);
            for (int i = 0; i < list->items->size; i++)
            {
                Value *item = (Value *)_list_getAt(list->items, i);
                set_add(result, *item);
            }
        }
        else if (IS_SET(iterable))
        {
            PiSet *set = AS_SET(iterable);
            for (int i = 0; i < set_size(set); i++)
                set_add(result, set_get(set, i));
        }
        else if (IS_STRING(iterable))
        {
            PiString *str = AS_STRING(iterable);
            for (int i = 0; i < str->length; i++)
            {
                char ch[2] = {str->chars[i], '\0'};
                Value value = NEW_OBJ(add_obj(vm, new_pistring(strdup(ch))));
                set_add(result, value);
            }
        }
        else if (IS_TUPLE(iterable))
        {
            PiTuple *tuple = AS_TUPLE(iterable);
            for (int i = 0; i < tuple->items->size; i++)
            {
                Value *item = (Value *)_list_getAt(tuple->items, i);
                set_add(result, *item);
            }
        }
        else
            vm_error(vm, "[set] argument must be a list, set, string, or tuple.");
    }

    return NEW_OBJ((Object *)result);
}

Value pi_copy(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[copy] expects one argument.");

    Value value = argv[0];

    if (!IS_OBJ(value))
        return value;

    switch (OBJ_TYPE(value))
    {
    case OBJ_STRING:
        return NEW_OBJ(add_obj(vm, new_pistring(strdup(AS_STRING(value)->chars))));

    case OBJ_LIST:
    {
        PiList *original = AS_LIST(value);
        List *items = list_create(sizeof(Value));
        for (int i = 0; i < LIST_SIZE(original->items); i++)
        {
            Value item = *(Value *)_list_getAt(original->items, i);
            Value copied = pi_copy(vm, 1, &item);
            _list_add(items, &copied);
        }

        PiList *copy = (PiList *)add_obj(vm, new_list(items));
        copy->is_numeric = original->is_numeric;
        return NEW_OBJ((Object *)copy);
    }

    case OBJ_TUPLE:
    {
        PiTuple *original = AS_TUPLE(value);
        List *items = list_create(sizeof(Value));
        for (int i = 0; i < LIST_SIZE(original->items); i++)
        {
            Value item = *(Value *)_list_getAt(original->items, i);
            Value copied = pi_copy(vm, 1, &item);
            _list_add(items, &copied);
        }

        return NEW_OBJ(add_obj(vm, new_tuple(items)));
    }

    case OBJ_MAP:
    {
        PiMap *original = AS_MAP(value);
        HT_Table *table = ht_create(sizeof(Value));
        Object *obj = add_obj(vm, new_map(table));
        PiMap *copy = (PiMap *)obj;

        HT_Iterator it = _ht_iterator(original->table);
        while (_ht_next(&it))
        {
            Value *item = it.value;
            if (!item)
                continue;

            Value copied = pi_copy(vm, 1, item);
            ht_put(copy->table, it.key, &copied);
        }

        return NEW_OBJ(obj);
    }

    case OBJ_SET:
    {
        PiSet *result = (PiSet *)new_set();
        PiSet *set = AS_SET(value);

        for (int i = 0; i < set_size(set); i++)
        {
            Value item = set_get(set, i);
            Value copied = pi_copy(vm, 1, &item);
            set_add(result, copied);
        }

        return NEW_OBJ(add_obj(vm, (Object *)result));
    }

    case OBJ_TENSOR:
    {
        PiTensor *original = AS_TENSOR(value);
        PiTensor *copy = (PiTensor *)add_obj(vm, new_tensor(original->ndim, original->shape, original->type));
        for (int i = 0; i < original->size; i++)
            tensor_setFlat(copy, i, tensor_getFlat(original, i));
        return NEW_OBJ((Object *)copy);
    }

    case OBJ_RANGE:
    {
        PiRange *range = AS_RANGE(value);
        return NEW_OBJ(add_obj(vm, new_range(range->start, range->end, range->step)));
    }

    case OBJ_SLICE:
    {
        PiSlice *slice = AS_SLICE(value);
        return NEW_OBJ(add_obj(vm, new_slice(slice->start, slice->stop, slice->step)));
    }

    default:
        return value;
    }
}

Value cl_add(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[add] expects at least two arguments: set and elements.");

    if (!IS_SET(argv[0]))
        vm_error(vm, "[add] first argument must be a set.");

    PiSet *set = AS_SET(argv[0]);

    for (int i = 1; i < argc; i++)
    {
        Value elem = argv[i];
        if (IS_ITERATOR(elem))
        {
            Value iterator_value;
            while (vm_iteratorNext(vm, AS_ITERATOR(elem), NEW_NIL(), &iterator_value))
                set_add(set, iterator_value);
            continue;
        }

        if (!IS_COLLECTION(elem))
        {

            set_add(set, elem);
        }
        else
        {

            Object *iterable = AS_OBJ(elem);
            iter_reset(iterable);
            while (iter_hasNext(iterable))
            {
                Value it_elem = iter_next(iterable);
                set_add(set, it_elem);
            }
        }
    }

    return argv[0];
}

Value cl_clear(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[clear] expects at least one argument");

    if (IS_LIST(argv[0]))
    {
        List *list = AS_CLIST(argv[0]);
        list_clear(list);
    }
    else if (IS_STRING(argv[0]))
    {
        PiString *str = AS_STRING(argv[0]);
        str->length = 0;
        str->chars[0] = '\0';
        str->hash = FNV_OFFSET;
    }
    else if (IS_SET(argv[0]))
    {

        PiSet *set = AS_SET(argv[0]);
        set_clear(set);
    }
    else
        vm_error(vm, "[clear] Argument must be a list, string, or set.");

    return argv[0];
}

Value cl_peek(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[peek] expects at least one argument.");

    Value arg = argv[0];

    if (IS_LIST(arg))
    {
        List *list = AS_CLIST(arg);
        if (list->size == 0)
            vm_error(vm, "[peek] Cannot peek from an empty list.");
        return *(Value *)_list_getAt(list, list->size - 1);
    }
    else if (IS_STRING(arg))
    {
        PiString *str = (PiString *)AS_OBJ(arg);
        int len = str->length;
        if (len == 0)
            vm_error(vm, "[peek] Cannot peek from an empty string.");

        char ch[2] = {str->chars[len - 1], '\0'};
        return NEW_OBJ(new_pistring(strdup(ch)));
    }
    else
        vm_error(vm, "[peek] Argument must be a list or a string.");

    return NEW_NIL();
}

Value cl_sort(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "[sort] expects one argument.");

    Value arg = argv[0];

    if (!IS_LIST(arg))
        vm_error(vm, "[sort] Argument must be a list.");

    List *list = AS_CLIST(arg);

    if (list->size == 0)
        return NEW_NIL();

    Value first = (*(Value *)_list_getAt(list, 0));

    if (!IS_STRING(first) && !IS_NUM(first))
        vm_error(vm, "[sort] List elements must all be numbers or strings.");

    for (int i = 1; i < list->size; i++)
    {
        Value item = (*(Value *)_list_getAt(list, i));
        if ((IS_NUM(first) && !IS_NUM(item)) || (IS_STRING(first) && !IS_STRING(item)))
            vm_error(vm, "[sort] List elements must all be of the same type.");
    }

    qsort(list->data, list->size, sizeof(Value), _compare);

    return NEW_NIL();
}

static void _col_root(VM *vm, Value value);

static int _sort_compare(VM *vm, Value a, Value b)
{
    if ((IS_NUM(a) || IS_BOOL(a)) && (IS_NUM(b) || IS_BOOL(b)))
    {
        double x = as_number(a), y = as_number(b);
        if (isnan(x) || isnan(y))
            return isnan(x) ? (isnan(y) ? 0 : 1) : -1;
        return (x > y) - (x < y);
    }
    if (IS_STRING(a) && IS_STRING(b))
        return strcmp(AS_CSTRING(a), AS_CSTRING(b));
    if ((IS_TUPLE(a) && IS_TUPLE(b)) || (IS_LIST(a) && IS_LIST(b)))
    {
        List *left = IS_TUPLE(a) ? AS_TUPLE(a)->items : AS_LIST(a)->items;
        List *right = IS_TUPLE(b) ? AS_TUPLE(b)->items : AS_LIST(b)->items;
        int n = left->size < right->size ? left->size : right->size;
        for (int i = 0; i < n; i++)
        {
            int cmp = _sort_compare(vm, *(Value *)_list_getAt(left, i),
                                    *(Value *)_list_getAt(right, i));
            if (cmp)
                return cmp;
        }
        return (left->size > right->size) - (left->size < right->size);
    }
    vm_error(vm, "[sort] elements are not comparable.");
    return 0;
}

Value pi_sort(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2)
        vm_error(vm, "[sort] expects an iterable and an optional key function.");
    _kw_check(vm, "sort", " key reverse ");
    Value key = argc == 2 ? argv[1] : NEW_NIL(), option;
    if (_kw_get(_kw_map(vm), "key", &option))
    {
        if (argc == 2)
            vm_error(vm, "[sort] key specified twice.");
        key = option;
    }
    if (!IS_NIL(key) && !IS_FUN(key))
        vm_error(vm, "[sort] key must be a function.");
    bool reverse = _kw_get(_kw_map(vm), "reverse", &option) && as_bool(option);
    if (!IS_OBJ(argv[0]) || !is_iterable(AS_OBJ(argv[0])))
        vm_error(vm, "[sort] expects an iterable.");

    int base = vm->sp;
    _col_root(vm, argv[0]);
    _col_root(vm, key);
    _col_root(vm, vm->_kw_args);
    Value result = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    _col_root(vm, result);
    Value iterator = vm_newIterator(vm, argv[0]);
    _col_root(vm, iterator);
    Value item;
    while (vm_iteratorNext(vm, AS_ITERATOR(iterator), NEW_NIL(), &item))
    {
        if (IS_OBJ(item))
            add_obj(vm, AS_OBJ(item));
        _list_add(AS_CLIST(result), &item);
        if (!IS_NUM(item))
            AS_LIST(result)->is_numeric = FALSE;
    }
    Value keys = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    _col_root(vm, keys);
    int count = AS_CLIST(result)->size;
    for (int i = 0; i < count; i++)
    {
        item = *(Value *)_list_getAt(AS_CLIST(result), i);
        Value sort_key = IS_NIL(key) ? item : call_func(vm, AS_FUN(key), 1, &item, NEW_NIL());
        if (IS_OBJ(sort_key))
            add_obj(vm, AS_OBJ(sort_key));
        _list_add(AS_CLIST(keys), &sort_key);
        if (!IS_NUM(sort_key))
            AS_LIST(keys)->is_numeric = FALSE;
    }
    Value tmp_items = NEW_OBJ(add_obj(vm, new_list(list_copy(AS_CLIST(result)))));
    _col_root(vm, tmp_items);
    AS_LIST(tmp_items)->is_numeric = FALSE;
    Value tmp_keys = NEW_OBJ(add_obj(vm, new_list(list_copy(AS_CLIST(keys)))));
    _col_root(vm, tmp_keys);
    AS_LIST(tmp_keys)->is_numeric = FALSE;
    for (int width = 1; width<count; width = width> count / 2 ? count : width * 2)
    {
        List *src = AS_CLIST(result), *src_keys = AS_CLIST(keys);
        List *dst = AS_CLIST(tmp_items), *dst_keys = AS_CLIST(tmp_keys);
        for (int start = 0; start < count;)
        {
            int mid = start + (width < count - start ? width : count - start);
            int end = mid + (width < count - mid ? width : count - mid);
            int l = start, r = mid;
            for (int j = start; j < end; j++)
            {
                int take_left = r == end;
                if (l < mid && r < end)
                {
                    int cmp = _sort_compare(vm, *(Value *)_list_getAt(src_keys, l), *(Value *)_list_getAt(src_keys, r));
                    take_left = reverse ? cmp >= 0 : cmp <= 0;
                }
                int index = take_left ? l++ : r++;
                _list_set(dst, j, _list_getAt(src, index));
                _list_set(dst_keys, j, _list_getAt(src_keys, index));
            }
            start = end;
        }
        Value swap = result;
        result = tmp_items;
        tmp_items = swap;
        swap = keys;
        keys = tmp_keys;
        tmp_keys = swap;
    }
    while (vm->sp > base)
        vm->stack[--vm->sp] = NEW_NIL();
    return result;
}

static void _col_root(VM *vm, Value value)
{
    if (vm->sp >= STACK_MAX)
        vm_error(vm, "[collection] stack overflow.");
    vm->stack[vm->sp++] = value;
}

static Value _col_iterator(VM *vm, Value value, const char *name)
{
    if (!IS_OBJ(value) || !is_iterable(AS_OBJ(value)))
        vm_errorf(vm, "[%s] expects an iterable.", name);
    return vm_newIterator(vm, value);
}

static Value _col_reduceIterable(VM *vm, int argc, Value *argv, int operation)
{
    const char *name = operation == 0 ? "sum" : operation == 1 ? "any"
                                                               : "all";
    if (argc != 1)
        vm_errorf(vm, "[%s] expects one iterable.", name);
    Value iterator = _col_iterator(vm, argv[0], name);
    _col_root(vm, iterator);
    double total = 0;
    bool result = operation == 2;
    Value item;
    while (vm_iteratorNext(vm, AS_ITERATOR(iterator), NEW_NIL(), &item))
    {
        if (operation == 0)
        {
            if (!IS_NUM(item))
                vm_error(vm, "[sum] iterable elements must be numbers.");
            total += AS_NUM(item);
        }
        else if (as_bool(item) == (operation == 1))
        {
            result = operation == 1;
            break;
        }
    }
    vm->stack[--vm->sp] = NEW_NIL();
    return operation == 0 ? NEW_NUM(total) : NEW_BOOL(result);
}

Value pi_sum(VM *vm, int argc, Value *argv) { return _col_reduceIterable(vm, argc, argv, 0); }
Value pi_any(VM *vm, int argc, Value *argv) { return _col_reduceIterable(vm, argc, argv, 1); }
Value pi_all(VM *vm, int argc, Value *argv) { return _col_reduceIterable(vm, argc, argv, 2); }

Value pi_enumerate(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "[enumerate] expects one iterable.");
    Value result = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    _col_root(vm, result);
    Value iterator = _col_iterator(vm, argv[0], "enumerate");
    _col_root(vm, iterator);
    Value item;
    int index = 0;
    while (vm_iteratorNext(vm, AS_ITERATOR(iterator), NEW_NIL(), &item))
    {
        List *pair = list_create(sizeof(Value));
        Value number = NEW_NUM(index++);
        _list_add(pair, &number);
        _list_add(pair, &item);
        Value entry = NEW_OBJ(add_obj(vm, new_list(pair)));
        _list_add(AS_CLIST(result), &entry);
        AS_LIST(result)->is_numeric = FALSE;
    }
    vm->stack[--vm->sp] = NEW_NIL();
    vm->stack[--vm->sp] = NEW_NIL();
    return result;
}

Value pi_mapGet(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || argc > 3 || !IS_MAP(argv[0]))
        vm_error(vm, "[get] expects a key and optional default.");
    return map_has(AS_MAP(argv[0]), argv[1]) ? map_get(AS_MAP(argv[0]), argv[1])
           : argc == 3                       ? argv[2]
                                             : NEW_NIL();
}

Value pi_mapItems(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_MAP(argv[0]))
        vm_error(vm, "[items] expects a map.");

    int base = vm->sp;
    Value result = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    _col_root(vm, result);

    HT_Iterator it = _ht_iterator(AS_MAP(argv[0])->table);
    while (_ht_next(&it))
    {
        List *pair = list_create(sizeof(Value));
        Value key = NEW_OBJ(add_obj(vm, new_pistring(strdup(it.key))));
        _col_root(vm, key);
        Value value = *(Value *)it.value;
        _list_add(pair, &key);
        _list_add(pair, &value);

        Value item = NEW_OBJ(add_obj(vm, new_tuple(pair)));
        _list_add(AS_CLIST(result), &item);
        AS_LIST(result)->is_numeric = FALSE;
        vm->stack[--vm->sp] = NEW_NIL();
    }

    while (vm->sp > base)
        vm->stack[--vm->sp] = NEW_NIL();
    return result;
}

Value cl_unshift(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[unshift] expects at least two arguments: collection and values.");

    Value target = argv[0];

    if (IS_LIST(target))
    {
        List *list = AS_CLIST(target);

        for (int i = 1; i < argc; i++)
            list_addFirst(list, &argv[i]);

        return NEW_NUM(list->size);
    }
    else if (IS_STRING(target))
    {
        PiString *str = AS_STRING(target);

        int total_len = str->length;
        for (int i = argc - 1; i >= 1; i--)
        {
            if (!IS_STRING(argv[i]))
                vm_error(vm, "[unshift] All values must be strings when prepending to a string.");
            total_len += AS_STRING(argv[i])->length;
        }

        char *new_chars = malloc(total_len + 1);
        int offset = 0;

        for (int i = argc - 1; i >= 1; i--)
        {
            PiString *s = AS_STRING(argv[i]);
            memcpy(new_chars + offset, s->chars, s->length);
            offset += s->length;
        }

        memcpy(new_chars + offset, str->chars, str->length);
        new_chars[total_len] = '\0';

        free(str->chars);
        str->chars = new_chars;
        str->length = total_len;
        str->hash = string_hash(str->chars, str->length);

        return NEW_NUM(str->length);
    }
    else
        vm_error(vm, "[unshift] First argument must be a list or a string.");

    return NEW_NIL(); // Unreachable
}

Value cl_append(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[append] expects at least two arguments: collection and values.");

    Value target = argv[0];

    if (IS_LIST(target))
    {
        List *list = AS_CLIST(target);

        for (int i = 1; i < argc; i++)
            _list_add(list, &argv[i]);

        return NEW_NUM(list->size);
    }
    else if (IS_STRING(target))
    {
        PiString *str = AS_STRING(target);

        int total_len = str->length;
        for (int i = 1; i < argc; i++)
        {
            if (!IS_STRING(argv[i]))
                vm_error(vm, "[append] All values must be strings when appending to a string.");
            total_len += AS_STRING(argv[i])->length;
        }

        char *new_chars = malloc(total_len + 1);
        memcpy(new_chars, str->chars, str->length);

        int offset = str->length;
        for (int i = 1; i < argc; i++)
        {
            PiString *s = AS_STRING(argv[i]);
            memcpy(new_chars + offset, s->chars, s->length);
            offset += s->length;
        }

        new_chars[total_len] = '\0';

        free(str->chars);
        str->chars = new_chars;
        str->length = total_len;
        str->hash = string_hash(str->chars, str->length);

        return NEW_NUM(str->length);
    }
    else
        vm_error(vm, "[append] First argument must be a list or a string.");

    return NEW_NIL(); // Unreachable
}

Value cl_contains(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[contains] expects two arguments at least: a collection and a value.");

    Value collection = argv[0];
    Value target = argv[1];

    if (IS_LIST(collection))
    {
        PiList *list = AS_LIST(collection);
        for (int i = 0; i < list->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(list->items, i);
            if (equals(item, target))
                return NEW_BOOL(TRUE);
        }
    }
    else if (IS_STRING(collection))
    {
        if (!IS_STRING(target))
            vm_error(vm, "[contains] When searching a string, the value must also be a string.");

        PiString *str = AS_STRING(collection);
        PiString *substr = AS_STRING(target);

        if (substr->length == 0 || substr->length > str->length)
            return NEW_BOOL(FALSE);

        for (int i = 0; i <= str->length - substr->length; i++)
        {
            if (strncmp(&str->chars[i], substr->chars, substr->length) == 0)
                return NEW_BOOL(TRUE);
        }
    }
    else if (IS_TUPLE(collection))
    {
        PiTuple *tuple = AS_TUPLE(collection);
        for (int i = 0; i < tuple->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(tuple->items, i);
            if (equals(item, target))
                return NEW_BOOL(TRUE);
        }
    }
    else if (IS_MAP(collection))
    {
        PiMap *map = AS_MAP(collection);
        return NEW_BOOL(map_has(map, target));
    }
    else if (IS_SET(collection))
    {
        PiSet *set = AS_SET(collection);
        bool found = set_has(set, target);
        return NEW_BOOL(found);
    }
    else
        vm_error(vm, "[contains] First argument must be a list, tuple, string, map, or set.");

    return NEW_BOOL(FALSE);
}

Value cl_indexOf(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[index_of] expects at least two arguments: a collection and a value.");

    Value collection = argv[0];
    Value target = argv[1];

    if (IS_LIST(collection))
    {
        PiList *list = AS_LIST(collection);
        for (int i = 0; i < list->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(list->items, i);
            if (equals(item, target))
                return NEW_NUM(i);
        }
    }
    else if (IS_STRING(collection))
    {
        if (!IS_STRING(target))
            vm_error(vm, "[index_of] When searching a string, the target must also be a string.");

        PiString *str = AS_STRING(collection);
        PiString *substr = AS_STRING(target);

        if (substr->length == 0 || substr->length > str->length)
            return NEW_NUM(-1);

        for (int i = 0; i <= str->length - substr->length; i++)
            if (strncmp(&str->chars[i], substr->chars, substr->length) == 0)
                return NEW_NUM(i);
    }
    else if (IS_TUPLE(collection))
    {
        PiTuple *tuple = AS_TUPLE(collection);
        for (int i = 0; i < tuple->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(tuple->items, i);
            if (equals(item, target))
                return NEW_NUM(i);
        }
    }
    else
        vm_error(vm, "[index_of] First argument must be a list, tuple, or string.");

    return NEW_NUM(-1);
}

Value cl_count(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[count] expects at least two arguments: a collection and a value.");

    Value collection = argv[0];
    Value target = argv[1];
    int count = 0;

    if (IS_LIST(collection))
    {
        PiList *list = AS_LIST(collection);
        for (int i = 0; i < list->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(list->items, i);
            if (equals(item, target))
                count++;
        }
    }
    else if (IS_TUPLE(collection))
    {
        PiTuple *tuple = AS_TUPLE(collection);
        for (int i = 0; i < tuple->items->size; i++)
        {
            Value item = *(Value *)_list_getAt(tuple->items, i);
            if (equals(item, target))
                count++;
        }
    }
    else if (IS_STRING(collection))
    {
        if (!IS_STRING(target))
            vm_error(vm, "[count] When counting in a string, the target must also be a string.");

        PiString *str = AS_STRING(collection);
        PiString *substr = AS_STRING(target);

        if (substr->length == 0)
            return NEW_NUM(0);

        for (int i = 0; i <= str->length - substr->length; i++)
            if (strncmp(&str->chars[i], substr->chars, substr->length) == 0)
                count++;
    }
    else if (IS_SET(collection))
    {
        Value args[2] = {collection, target};
        Value contains = cl_contains(vm, 2, args);
        return NEW_NUM(as_bool(contains) ? 1 : 0);
    }
    else
        vm_error(vm, "[count] First argument must be a list, tuple, string, or set.");

    return NEW_NUM(count);
}

Value cl_concat(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[concat] expects at least two arguments.");

    Value left = argv[0];
    Value right = argv[1];

    if (IS_LIST(left) && IS_LIST(right))
    {
        PiList *l_list = AS_LIST(left);
        PiList *r_list = AS_LIST(right);
        List *result = list_copy(l_list->items);
        list_addAll(result, r_list->items);
        return NEW_OBJ(add_obj(vm, new_list(result)));
    }
    else if (IS_TUPLE(left) && IS_TUPLE(right))
    {
        PiTuple *l_tuple = AS_TUPLE(left);
        PiTuple *r_tuple = AS_TUPLE(right);
        List *result = list_copy(l_tuple->items);
        list_addAll(result, r_tuple->items);
        return NEW_OBJ(add_obj(vm, new_tuple(result)));
    }
    else if (IS_STRING(left) && IS_STRING(right))
    {
        const char *l_str = AS_STRING(left)->chars;
        const char *r_str = AS_STRING(right)->chars;
        size_t l_len = AS_STRING(left)->length;
        size_t r_len = AS_STRING(right)->length;
        char *res = malloc(l_len + r_len + 1);
        if (!res)
            vm_error(vm, "Memory allocation failed.");
        memcpy(res, l_str, l_len);
        memcpy(res + l_len, r_str, r_len + 1);
        return NEW_OBJ(add_obj(vm, new_pistring(res)));
    }

    vm_error(vm, "[concat] expects both arguments to be lists, tuples, or strings.");
    return NEW_NIL();
}

Value pi_tuple(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
    {
        List *items = list_create(sizeof(Value));
        return NEW_OBJ(add_obj(vm, new_tuple(items)));
    }

    if (argc == 1)
    {
        Value arg = argv[0];
        if (IS_LIST(arg))
        {
            PiList *list = AS_LIST(arg);
            return NEW_OBJ(add_obj(vm, new_tuple(list_copy(list->items))));
        }
        else if (IS_TUPLE(arg))
        {
            PiTuple *tuple = AS_TUPLE(arg);
            return NEW_OBJ(add_obj(vm, new_tuple(list_copy(tuple->items))));
        }
        else if (IS_STRING(arg))
        {
            PiString *str = AS_STRING(arg);
            List *items = list_create(sizeof(Value));
            for (int i = 0; i < str->length; i++)
            {
                char *ch = malloc(2);
                ch[0] = str->chars[i];
                ch[1] = '\0';
                Value value = NEW_OBJ(add_obj(vm, new_pistring(ch)));
                _list_add(items, &value);
            }
            return NEW_OBJ(add_obj(vm, new_tuple(items)));
        }
    }

    List *items = list_create(sizeof(Value));
    for (int i = 0; i < argc; i++)
        _list_add(items, &argv[i]);

    return NEW_OBJ(add_obj(vm, new_tuple(items)));
}

Value cl_repeat(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[repeat] expects two arguments: a collection and a repeat count.");

    Value collection = argv[0];
    if (!IS_NUM(argv[1]))
        vm_error(vm, "[repeat] repeat count must be a number.");

    int times = (int)as_number(argv[1]);
    if (times < 0)
        times = 0;

    if (IS_LIST(collection))
    {
        PiList *list = AS_LIST(collection);
        List *result = list_create(sizeof(Value));
        for (int i = 0; i < times; i++)
            list_addAll(result, list->items);

        Object *o = add_obj(vm, new_list(result));
        return NEW_OBJ(o);
    }
    else if (IS_TUPLE(collection))
    {
        PiTuple *tuple = AS_TUPLE(collection);
        List *result = list_create(sizeof(Value));
        for (int i = 0; i < times; i++)
            list_addAll(result, tuple->items);
        Object *o = add_obj(vm, new_tuple(result));
        return NEW_OBJ(o);
    }
    else if (IS_STRING(collection))
    {
        const char *str = AS_STRING(collection)->chars;
        size_t len = AS_STRING(collection)->length;
        size_t total = len * (size_t)times;
        char *res = malloc(total + 1);
        if (!res)
            vm_error(vm, "Memory allocation failed.");
        for (int i = 0; i < times; i++)
            memcpy(res + i * len, str, len);
        res[total] = '\0';
        return NEW_OBJ(add_obj(vm, new_pistring(res)));
    }

    vm_error(vm, "[repeat] expects a list, tuple, or string as the first argument.");
    return NEW_NIL();
}

Value cl_reverse(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[reverse] expects one argument at least: a list or a string.");

    Value input = argv[0];

    if (IS_LIST(input))
    {
        List *list = AS_CLIST(input);
        int size = list->size;

        List *copy = list_copy(list);
        for (int i = 0; i < size / 2; i++)
        {
            Value *a = (Value *)_list_getAt(copy, i);
            Value *b = (Value *)_list_getAt(copy, size - i - 1);
            Value tmp = *a;
            *a = *b;
            *b = tmp;
        }

        return NEW_OBJ(new_list(copy));
    }
    else if (IS_STRING(input))
    {
        PiString *str = AS_STRING(input);
        int len = str->length;
        char *reversed = malloc(len + 1);

        for (int i = 0; i < len; i++)
            reversed[i] = str->chars[len - i - 1];

        reversed[len] = '\0';
        return NEW_OBJ(new_pistring(reversed));
    }
    else
    {
        vm_error(vm, "[reverse] argument must be a list or a string.");
    }

    return NEW_NIL();
}

Value cl_flat(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[flat] expects one argument: a list.");

    if (!IS_LIST(argv[0]))
        vm_error(vm, "[flat] argument must be a list.");

    PiList *input = AS_LIST(argv[0]);
    List *result = list_create(sizeof(Value));

    for (int i = 0; i < input->items->size; i++)
    {
        Value item = *(Value *)_list_getAt(input->items, i);
        if (IS_LIST(item))
        {
            PiList *nested = AS_LIST(item);
            for (int j = 0; j < nested->items->size; j++)
                _list_add(result, _list_getAt(nested->items, j));
        }
        else
            _list_add(result, &item);
    }

    return NEW_OBJ(add_obj(vm, new_list(result)));
}

Value cl_shuffle(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[shuffle] expects one argument at least: a list.");

    if (!IS_LIST(argv[0]))
        vm_error(vm, "[shuffle] argument must be a list.");

    PiList *list = AS_LIST(argv[0]);
    int size = list->items->size;

    // Seed RNG once
    // Seed once so repeated shuffle calls do not reset randomness.
    static bool seeded = FALSE;
    if (!seeded)
    {
        srand((unsigned int)time(NULL));
        seeded = TRUE;
    }

    for (int i = size - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        Value *a = (Value *)_list_getAt(list->items, i);
        Value *b = (Value *)_list_getAt(list->items, j);
        Value tmp = *a;
        *a = *b;
        *b = tmp;
    }

    return argv[0];
}

Value cl_copy(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[copy] expects one argument at least!.");

    Value input = argv[0];

    if (IS_STRING(input))
    {
        PiString *str = AS_STRING(input);
        return NEW_OBJ(new_pistring(strdup(str->chars)));
    }
    else if (IS_LIST(input))
    {
        PiList *orig = AS_LIST(input);
        List *copied_items = list_create(sizeof(Value));

        for (int i = 0; i < orig->items->size; i++)
        {
            Value *item = (Value *)_list_getAt(orig->items, i);
            // Collection method copy is shallow; pi_copy() above is the deep-copy builtin.
            _list_add(copied_items, item);
        }

        PiList *result = (PiList *)new_list(copied_items);
        result->is_numeric = orig->is_numeric;

        return NEW_OBJ(result);
    }
    else if (IS_SET(input))
    {
        PiSet *orig = AS_SET(argv[0]);
        PiSet *result = (PiSet *)new_set();

        for (int i = 0; i < set_size(orig); i++)
            set_add(result, set_get(orig, i));

        return NEW_OBJ((Object *)result);
    }

    vm_error(vm, "[copy] only works with lists or strings or sets.");
    return NEW_NIL();
}

Value cl_zip(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[zip] expects at least two iterables.");

    int base = vm->sp;
    Value result = NEW_OBJ(add_obj(vm, new_list(list_create(sizeof(Value)))));
    _col_root(vm, result);
    for (int i = 0; i < argc; i++)
        _col_root(vm, argv[i]);
    for (int i = 0; i < argc; i++)
        _col_root(vm, _col_iterator(vm, argv[i], "zip"));

    for (;;)
    {
        Value row = NEW_OBJ(add_obj(vm, new_tuple(list_create(sizeof(Value)))));
        _col_root(vm, row);
        bool complete = TRUE;
        for (int i = 0; i < argc; i++)
        {
            Value item;
            if (!vm_iteratorNext(vm, AS_ITERATOR(vm->stack[base + 1 + argc + i]), NEW_NIL(), &item))
            {
                complete = FALSE;
                break;
            }
            if (IS_OBJ(item))
                add_obj(vm, AS_OBJ(item));
            _list_add(AS_TUPLE(row)->items, &item);
        }
        if (complete)
        {
            _list_add(AS_CLIST(result), &row);
            AS_LIST(result)->is_numeric = FALSE;
        }
        vm->stack[--vm->sp] = NEW_NIL();
        if (!complete)
            break;
    }
    while (vm->sp > base)
        vm->stack[--vm->sp] = NEW_NIL();
    return result;
}

Value cl_join(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2)
        vm_error(vm, "[join] expects a list, tuple, or string, and an optional separator.");

    Value collection = argv[0];
    const char *separator = "";
    if (argc == 2)
    {
        if (!IS_STRING(argv[1]))
            vm_error(vm, "[join] separator must be a string.");
        separator = AS_CSTRING(argv[1]);
    }

    if (IS_STRING(collection))
        return collection;

    if (!IS_LIST(collection) && !IS_TUPLE(collection))
        vm_error(vm, "[join] first argument must be a list, tuple, or string.");

    List *items = IS_LIST(collection) ? AS_LIST(collection)->items : AS_TUPLE(collection)->items;
    int size = LIST_SIZE(items);
    size_t sep_len = strlen(separator);
    size_t result_len = 0;
    char **parts = NULL;

    if (size > 0)
    {
        parts = malloc(sizeof(char *) * size);
        if (!parts)
            vm_error(vm, "Memory allocation failed.");
    }

    for (int i = 0; i < size; i++)
    {
        Value item = *(Value *)_list_getAt(items, i);
        parts[i] = as_string(item);
        result_len += strlen(parts[i]);
        if (i > 0)
            result_len += sep_len;
    }

    char *result = malloc(result_len + 1);
    if (!result)
        vm_error(vm, "Memory allocation failed.");

    char *cursor = result;
    for (int i = 0; i < size; i++)
    {
        if (i > 0 && sep_len > 0)
        {
            memcpy(cursor, separator, sep_len);
            cursor += sep_len;
        }

        size_t part_len = strlen(parts[i]);
        memcpy(cursor, parts[i], part_len);
        cursor += part_len;
        free(parts[i]);
    }

    free(parts);
    *cursor = '\0';

    return NEW_OBJ(add_obj(vm, new_pistring(result)));
}

Value pi_join(VM *vm, int argc, Value *argv)
{
    return cl_join(vm, argc, argv);
}

Value pi_stringJoin(VM *vm, int argc, Value *argv)
{
    if (argc != 2)
        vm_error(vm, "[join] expects one iterable.");

    Value args[2] = {pi_list(vm, 1, &argv[1]), argv[0]};
    return cl_join(vm, 2, args);
}

Value cl_isIterable(VM *vm, int argc, Value *argv)
{
    if (argc < 1)
        vm_error(vm, "[is_iterable] expects at least one argument.");

    return NEW_BOOL(IS_OBJ(argv[0]) && is_iterable(AS_OBJ(argv[0])));
}

Value pi_iter(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2)
        vm_error(vm, "iter() expects one iterable and an optional cycle flag.");

    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "cycle");

    Value cycle_value = NEW_NIL();
    bool has_cycle_keyword = _kw_get(kwargs, "cycle", &cycle_value);

    if (has_cycle_keyword && argc > 1)
        vm_error(vm, "iter() cycle was provided more than once.");

    if (argc > 1)
        cycle_value = argv[1];

    bool cycle = FALSE;
    if (!IS_NIL(cycle_value))
    {
        if (!IS_BOOL(cycle_value))
            vm_error(vm, "iter() cycle must be a boolean.");
        cycle = AS_BOOL(cycle_value);
    }

    Value iterator = vm_newIterator(vm, argv[0]);
    AS_ITERATOR(iterator)->cycle = cycle;
    return iterator;
}

Value pi_nextValue(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || argc > 2)
        vm_error(vm, "next() expects an iterator and an optional default value.");

    PiMap *kwargs = _kw_map(vm);
    _kw_validate(vm, kwargs, "default");

    Value default_value = NEW_NUM(0);
    bool has_default_keyword = _kw_get(kwargs, "default", &default_value);

    if (has_default_keyword && argc > 1)
        vm_error(vm, "next() default was provided more than once.");

    if (argc > 1)
        default_value = argv[1];

    if (!IS_ITERATOR(argv[0]))
        vm_error(vm, "next() expects an iterator returned by iter().");

    Value result;
    vm_iteratorNext(vm, AS_ITERATOR(argv[0]), default_value, &result);
    return result;
}

// Functions exported by the col module.
static BuiltinFunc col_functions[] = {
    {"peek", cl_peek},
    {"sort", cl_sort},
    {"unshift", cl_unshift},
    {"append", cl_append},
    {"contains", cl_contains},
    {"indexOf", cl_indexOf},
    {"reverse", cl_reverse},
    {"shuffle", cl_shuffle},
    {"copy", cl_copy},
    {"zip", cl_zip},
    {"join", cl_join},
    {"is_iterable", cl_isIterable},
    {"add", cl_add},
    {"clear", cl_clear},
};

DEFINE_BUILTIN_MODULE(module_col, "col", col_functions, NULL);
