#ifndef PI_KWARGS_H
#define PI_KWARGS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../pi_vm.h"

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