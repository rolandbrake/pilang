#include <stdint.h>
#include "pi_func.h"
#include "pi_object.h"
#include "pi_string.h"
#include <string.h>

Object *new_func(char *name, ObjCode *body, List *params, UpValue **upvalues, Object *instance)
{

    Object *object = (Object *)malloc(sizeof(Function));

    object->type = OBJ_FUN;

    object->is_marked = FALSE;
    object->in_gcList = FALSE;
    object->gc_color = GC_WHITE;
    object->next = NULL;

    Function *fn = (Function *)object;

    fn->name = name ? strdup(name) : strdup("<FUN>");

    fn->params = params ? params : list_create(sizeof(Value));
    fn->arity = fn->params ? fn->params->size : 0;
    // Parameter names are shared with the compiled function body.
    fn->param_names = (body && body->param_names) ? body->param_names : NULL;
    fn->owns_params = TRUE;

    fn->body = body;
    fn->constants = NULL;
    fn->names = NULL;
    fn->instrs = NULL;

    fn->flags = FUNC_NEED_ARGS | FUNC_NEED_KWARGS;

    fn->global_valid = FALSE;
    fn->glonal_index = -1;

    fn->native = NULL;
    fn->globals = NULL;

    fn->upvalues = upvalues;
    fn->owns_upvalues = upvalues != NULL;

    fn->instance = instance;

    fn->owner = NULL;
    fn->bound_source = NULL;

    int count = 0;
    if (upvalues)
        while (upvalues[count] != NULL)
            count++;

    fn->upvalue_count = count;

    return object;
}

Value *new_native(const char *name, NativeFunc func)
{

    Value *val = malloc(sizeof(Value));
    val->type = VAL_OBJ;
    val->data.object = (Object *)malloc(sizeof(Function));

    val->data.object->type = OBJ_FUN;

    val->data.object->is_marked = TRUE;
    val->data.object->in_gcList = FALSE;
    val->data.object->gc_color = GC_WHITE;

    val->data.object->next = NULL;

    Function *fn = (Function *)val->data.object;

    fn->name = strdup(name); // Allocate and copy name string

    fn->params = NULL;
    fn->arity = 0;

    fn->param_names = NULL;
    fn->owns_params = FALSE;

    fn->body = NULL;
    fn->constants = NULL;
    fn->names = NULL;

    fn->instrs = NULL;
    fn->globals = NULL;

    fn->flags = FUNC_NATIVE;

    fn->global_valid = FALSE;
    fn->glonal_index = -1;

    fn->native = func;

    fn->upvalues = NULL;
    fn->upvalue_count = 0;
    fn->owns_upvalues = FALSE;

    fn->instance = NULL;
    fn->owner = NULL;
    fn->bound_source = NULL;

    return val;
}

/**
 * Shared bytecode call core: sets up the call frame, stack layout, parameter
 * defaults, positional args, and implicit args/kwargs locals.
 *
 * `receiver` is the method's `this` (may be NULL). It is stored in vm->receiver
 * and in the saved Frame, so no bound Function copy is needed.
 */
static Value _call_bytecode(VM *vm, Function *function, Object *receiver,
                            bool is_method, bool need_args, bool need_kwargs,
                            size_t argc, Value *argv, Value kw_args)
{
    // save caller frame
    if (vm->frame_sp >= STACK_MAX)
        vm_error(vm, "[frame] Stack overflow.");

    Frame *frame = &vm->frames[vm->frame_sp++];
    frame->pc = vm->pc;
    frame->sp = vm->sp;
    frame->bp = vm->bp;
    frame->ip = vm->ip;
    frame->code = vm->code;
    frame->constants = vm->constants;
    frame->names = vm->names;
    frame->instrs = vm->instrs;
    frame->iters_top = vm->iter_sp;
    frame->globals = vm->globals;
    frame->global_cache = vm->global_cache;
    frame->function = (Function *)vm->function; /* save BEFORE overwrite */
    frame->is_recursive = FALSE;
    frame->receiver = vm->receiver;

    // switch to callee context
    vm->function = (Object *)function;
    vm->receiver = is_method ? receiver : NULL;
    vm->code = function->body->data;
    vm->global_cache = &function->body->global_cache;

    /* Only override if the function carries its own tables. */
    if (function->constants)
        vm->constants = function->constants;
    if (function->names)
        vm->names = function->names;
    if (function->instrs)
        vm->instrs = function->instrs;
    if (function->globals)
        vm->globals = function->globals;

    vm->pc = 0;
    vm->ip = 0;
    vm->bp = vm->sp;

    // Resolve param count and stack layout offsets
    size_t param_count = (size_t)function->arity;
    size_t arg_offset = 0;   /* extra leading slot for implicit `this` */
    size_t param_offset = 0; /* skip slot 0 when `this` is a named param */
    Value instance = NEW_NIL();

    if (is_method)
    {
        if (receiver != NULL)
            instance = NEW_OBJ(add_obj(vm, receiver));

        /* param_this: user declared `this` explicitly in the param list. */
        bool param_this = function->param_names &&
                          (size_t)LIST_SIZE(function->param_names) + 1 == param_count;

        if (!param_this)
        {
            vm->stack[vm->bp] = instance; /* implicit this at slot 0 */
            arg_offset = 1;
        }
        else
            param_offset = 1; /* named this occupies param slot 0; skip for positionals */
    }

    // set up stack frame
    size_t param_base = vm->bp + arg_offset;
    size_t aux_base = param_base + param_count;

    /* Reserve this frame before a deferred default makes a nested call. */
    vm->stack[aux_base] = NEW_NIL();
    vm->stack[aux_base + 1] = NEW_NIL();
    vm->sp = aux_base + 2;

    /* Native callbacks commonly supply every positional argument directly. */
    if (!is_method && !need_args && !need_kwargs && IS_NIL(kw_args) &&
        argc == param_count)
    {
        for (size_t i = 0; i < argc; i++)
            vm->stack[param_base + i] = argv[i];
        goto execute;
    }

    bool provided[256];
    memset(provided, 0, param_count < sizeof(provided) ? param_count : sizeof(provided));

    /* Overwrite slot 0 with instance when this is a named param. */
    if (is_method && param_offset == 1 && param_count > 0)
    {
        vm->stack[param_base] = instance;
        provided[0] = TRUE;
    }

    // Copy positional arguments
    if (argc > 0)
    {
        size_t positional_count = argc < param_count ? argc : param_count;
        for (size_t i = 0; i < positional_count; i++)
        {
            size_t slot = i + param_offset;
            if (slot < param_count)
            {
                vm->stack[param_base + slot] = argv[i];
                provided[slot] = TRUE;
            }
        }
    }

    // Apply keyword arguments overrides
    if (!IS_NIL(kw_args) && IS_MAP(kw_args) && function->param_names)
    {
        PiMap *kw_map = AS_MAP(kw_args);
        int name_count = LIST_SIZE(function->param_names);

        for (int i = 0; i < name_count; i++)
        {
            char *param_name = string_get(function->param_names, i);
            Value *kw_value = _ht_get(kw_map->table, param_name);
            if (!kw_value)
                continue;

            size_t slot = (size_t)i + param_offset;
            if (slot >= param_count)
                continue;

            /* Reject: same slot already filled by a positional arg. */
            if (slot < argc + param_offset)
                vm_error(vm, "Function argument got multiple values.");

            vm->stack[param_base + slot] = *kw_value;
            provided[slot] = TRUE;
        }
    }

    /*
     * Deferred defaults run only when an argument is omitted. Method defaults
     * take the current instance as their sole parameter; nil means no default.
     */
    Value *defaults = (Value *)function->params->data;
    for (size_t i = param_offset; i < param_count; i++)
    {
        if (provided[i])
            continue;

        Value default_value = defaults[i];
        if (IS_FUN(default_value))
        {
            Function *default_function = AS_FUN(default_value);
            vm->stack[param_base + i] = default_function->arity == 1
                                            ? call_func(vm, default_function, 1, &instance, NEW_NIL())
                                            : call_func(vm, default_function, 0, NULL, NEW_NIL());
        }
        else
            vm->stack[param_base + i] = NEW_NIL();
    }

    if (!need_args && !need_kwargs)
    {
        vm->stack[aux_base] = NEW_NIL();
        vm->stack[aux_base + 1] = NEW_NIL();
        vm->sp = aux_base + 2;
        goto execute;
    }

    // Implicit args and kwargs locals
    if (need_args)
    {
        List *_args = list_create(sizeof(Value));
        if (is_method)
            _list_add(_args, &instance);
        for (size_t i = 0; i < argc; i++)
            _list_add(_args, &argv[i]);
        vm->stack[aux_base] = NEW_OBJ(add_obj(vm, new_list(_args)));
    }
    else
        vm->stack[aux_base] = NEW_NIL();

    vm->stack[aux_base + 1] = need_kwargs
                                  ? ((IS_OBJ(kw_args) && OBJ_TYPE(kw_args) == OBJ_MAP)
                                         ? kw_args
                                         : NEW_OBJ(add_obj(vm, new_map(ht_create(sizeof(Value))))))
                                  : NEW_NIL();

    vm->sp = aux_base + 2;

execute:
    // Execute callee
    {
        /* vm->error_pc is the offset of the call that is currently running in
         * the caller's code. The callee overwrites it with offsets from its own
         * code (and runs with its own line table), so keep the caller's value
         * and restore it afterwards. A native such as map() that reports an
         * error after its callback returns then still points at the right line.
         * Inside the callee, start from its first instruction instead of
         * inheriting an offset that belongs to the caller. */
        int saved_error_pc = vm->error_pc;
        vm->error_pc = 0;

        vm_run(vm);

        vm->error_pc = saved_error_pc;
    }

    /* Return value sits on top of stack after vm_run() returns. */
    if (vm->sp <= 0)
        vm_error(vm, "Stack underflow after function return.");
    return vm->stack[--vm->sp];
}

/**
 * Calls a Pilang function (native, plain, or an already-bound method).
 */
Value call_func(VM *vm, Function *function, size_t argc, Value *argv, Value kw_args)
{

    if (FUNC_HAS_FLAG(function, FUNC_NATIVE))
    {
        Object *prev_native = vm->active_native;
        Value prev_kwargs = vm->_kw_args;

        vm->active_native = (Object *)function;
        vm->_kw_args = kw_args;

        if (FUNC_HAS_FLAG(function, FUNC_METHOD) && function->instance != NULL)
        {
            Value inline_argv[9];
            Value *method_argv = argc <= 8
                                     ? inline_argv
                                     : malloc(sizeof(Value) * (argc + 1));
            if (!method_argv)
                vm_error(vm, "Memory allocation failed for native method arguments.");

            method_argv[0] = NEW_OBJ(function->instance);
            for (size_t i = 0; i < argc; i++)
                method_argv[i + 1] = argv[i];

            Value result = function->native(vm, (int)argc + 1, method_argv);
            if (argc > 8)
                free(method_argv);

            vm->_kw_args = prev_kwargs;
            vm->active_native = prev_native;
            return result;
        }

        Value result = function->native(vm, argc, argv);
        vm->_kw_args = prev_kwargs;
        vm->active_native = prev_native;
        return result;
    }

    bool is_method = FUNC_HAS_FLAG(function, FUNC_METHOD);
    return _call_bytecode(vm, function, is_method ? function->instance : NULL,
                          is_method,
                          FUNC_HAS_FLAG(function, FUNC_NEED_ARGS),
                          FUNC_HAS_FLAG(function, FUNC_NEED_KWARGS),
                          argc, argv, kw_args);
}

/**
 * Calls a bytecode method on `receiver` without allocating a bound Function.
 * The need_args/need_kwargs flags are the ones _bind() would have computed for
 * the bound copy: only the body's method_* flags apply.
 */
Value call_method(VM *vm, Function *function, Object *receiver,
                  size_t argc, Value *argv, Value kw_args)
{
    return _call_bytecode(vm, function, receiver, TRUE,
                          function->body && function->body->method_need_args,
                          function->body && function->body->method_need_kwargs,
                          argc, argv, kw_args);
}

Value call_funcv(VM *vm, Function *function, size_t argc, ...)
{
    va_list args;
    va_start(args, argc);

    Value *argv = malloc(sizeof(Value) * argc);
    for (size_t i = 0; i < argc; i++)
        argv[i] = va_arg(args, Value);

    va_end(args);

    Value result = call_func(vm, function, argc, argv, NEW_NIL());

    free(argv);

    return result;
}
// Frees only resources owned directly by the Function object.
void free_func(Function *fn)
{
    free(fn->name);
    if (fn->owns_params && fn->params)
        list_free(fn->params); // Free the parameter list
    if (fn->owns_upvalues && fn->upvalues)
    {
        for (int i = 0; i < fn->upvalue_count; i++)
        {
            UpValue *upvalue = fn->upvalues[i];
            if (upvalue && --upvalue->ref_count <= 0)
                free(upvalue);
        }
        free(fn->upvalues);
    }
}