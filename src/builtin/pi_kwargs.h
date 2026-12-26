#ifndef PI_KWARGS_H
#define PI_KWARGS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../pi_vm.h"
#include "../pi_tensor.h"

/* A 0-d tensor behaves like a number. */
static inline Value _plain_scalar(Value v)
{
    if (IS_TENSOR(v) && AS_TENSOR(v)->ndim == 0)
        return NEW_NUM(tensor_getFlat(AS_TENSOR(v), 0));
    return v;
}

/* Builds a (nested) list from one dimension of a tensor. */
static inline Value _plain_tensor(VM *vm, PiTensor *t, int dim, int *next)
{
    if (dim == t->ndim)
        return NEW_NUM(tensor_getFlat(t, (*next)++));

    List *items = list_create(VALUE_SIZE);
    for (int i = 0; i < t->shape[dim]; i++)
    {
        Value item = _plain_tensor(vm, t, dim + 1, next);
        _list_add(items, &item);
    }
    return NEW_OBJ(add_obj(vm, new_list(items)));
}

/* Converts tensors of up to max_ndim dimensions, including ones held in lists.
   Larger tensors are kept for functions that read them directly. The user's
   lists are never modified: a list is copied only if something in it changes. */
static inline Value _plain_value(VM *vm, Value v, int max_ndim, int depth)
{
    if (IS_TENSOR(v))
    {
        int next = 0;
        if (AS_TENSOR(v)->ndim > max_ndim)
            return v;
        return _plain_tensor(vm, AS_TENSOR(v), 0, &next);
    }
    if (!IS_LIST(v) || depth >= 4)
        return v;

    List *source = AS_LIST(v)->items;
    List *copy = NULL;
    for (int i = 0; i < LIST_SIZE(source); i++)
    {
        Value item = *(Value *)_list_getAt(source, i);
        Value plain = _plain_value(vm, item, max_ndim, depth + 1);
        int changed = IS_TENSOR(item) ? !IS_TENSOR(plain)
                                      : IS_LIST(item) && AS_LIST(plain) != AS_LIST(item);
        if (changed && !copy)
        {
            copy = list_create(VALUE_SIZE);
            for (int j = 0; j < i; j++)
                _list_add(copy, _list_getAt(source, j));
        }
        if (copy)
            _list_add(copy, &plain);
    }
    return copy ? NEW_OBJ(add_obj(vm, new_list(copy))) : v;
}

/* Call at the top of a native function to accept tensor arguments. */
static inline void _plain_args(VM *vm, int argc, Value *argv, int max_ndim)
{
    for (int i = 0; i < argc; i++)
        argv[i] = _plain_value(vm, argv[i], max_ndim, 0);
}

/* Positional calls leave this nil, so they avoid all keyword lookups. */
static inline PiMap *_kw_map(VM *vm)
{
    return vm && IS_MAP(vm->_kw_args) ? AS_MAP(vm->_kw_args) : NULL;
}

static inline bool _kw_get(PiMap *kwargs, const char *name, Value *out)
{
    if (!kwargs || !name || !out)
        return FALSE;
    Value *value = _ht_get(kwargs->table, name);
    if (!value)
        return FALSE;
    *out = *value;
    return TRUE;
}

static inline void _kw_validate(VM *vm, PiMap *kwargs, const char *allowed)
{
    if (!kwargs)
        return;

    HT_Iterator it = _ht_iterator(kwargs->table);
    while (_ht_next(&it))
        if (strcmp(it.key, allowed) != 0)
            vm_error(vm, "Unexpected keyword argument.");
}

/* `allowed` is a space separated list with a leading and trailing space. */
static inline void _kw_check(VM *vm, const char *func, const char *allowed)
{
    PiMap *kw = _kw_map(vm);
    if (!kw)
        return;

    HT_Iterator it = _ht_iterator(kw->table);
    while (_ht_next(&it))
    {
        char key[48];
        snprintf(key, sizeof(key), " %s ", it.key);
        if (!strstr(allowed, key))
            vm_errorf(vm, "%s() got an unexpected keyword argument '%s'.", func, it.key);
    }
}

static inline int _kw_number(VM *vm, const char *name, double *out)
{
    Value v;
    if (!_kw_get(_kw_map(vm), name, &v) || IS_NIL(v))
        return 0;
    v = _plain_scalar(v);
    if (IS_BOOL(v))
        *out = AS_BOOL(v) ? 1.0 : 0.0;
    else if (IS_NUM(v))
        *out = AS_NUM(v);
    else
        vm_errorf(vm, "Keyword argument '%s' must be a number or boolean.", name);
    return 1;
}

static inline const char *_kw_string(VM *vm, const char *name)
{
    Value v;
    if (!_kw_get(_kw_map(vm), name, &v) || IS_NIL(v))
        return NULL;
    if (!IS_STRING(v))
        vm_errorf(vm, "Keyword argument '%s' must be a string.", name);
    return AS_CSTRING(v);
}

static inline void _kw_setText(VM *vm, const char *name, char **dst)
{
    const char *text = _kw_string(vm, name);
    if (!text)
        return;
    free(*dst);
    *dst = strdup(text);
}

#endif // PI_KWARGS_H