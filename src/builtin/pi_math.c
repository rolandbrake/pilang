#include <math.h>
#include <time.h>
#include <stdlib.h>

#include "pi_math.h"
#include "pi_builtin.h"
#include "tensor/tn_math.h"
#include "tensor/tn_reduce.h"
#include "../common.h"

// xoshiro32** uses four 32-bit state values. splitmix32 expands a single seed into this state.
static uint32_t rng_state[4];
static int rng_initialized = 0;

/* One implementation for numbers, lists and tensors.
   `valid` may be NULL. It is checked for numbers and list elements; tensors
   follow IEEE rules instead and give NaN or -inf, like tensor.log. */
static Value _math_unary(VM *vm, int argc, Value *argv, double (*fn)(double),
                         bool (*valid)(double), bool keep_dtype,
                         const char *name, const char *domain)
{
    if (argc == 0)
        vm_errorf(vm, "[%s] expects a number, a list of numbers or a tensor.", name);

    Value arg = argv[0];

    if (IS_TENSOR(arg))
        return tn_mapUnary(vm, AS_TENSOR(arg), fn, keep_dtype);

    if (is_numeric(arg))
    {
        double x = as_number(arg);
        if (valid && !valid(x))
            vm_errorf(vm, "[%s] %s", name, domain);
        return NEW_NUM(fn(x));
    }

    if (!IS_LIST(arg))
        vm_errorf(vm, "[%s] expects a number, a list of numbers or a tensor.", name);

    List *input = AS_CLIST(arg);
    List *result = list_create(sizeof(Value));

    for (int i = 0; i < input->size; i++)
    {
        Value item = *(Value *)_list_getAt(input, i);
        if (!is_numeric(item))
            vm_errorf(vm, "[%s] All elements in the list must be numeric.", name);

        double x = as_number(item);
        if (valid && !valid(x))
            vm_errorf(vm, "[%s] %s", name, domain);

        Value value = NEW_NUM(fn(x));
        _list_add(result, &value);
    }

    PiList *list = (PiList *)new_list(result);
    list->is_numeric = TRUE;
    return NEW_OBJ(list);
}

static bool _in_unitRange(double x) { return !(x < -1.0 || x > 1.0); }
static bool _is_positive(double x) { return !(x <= 0.0); }
static double _to_degrees(double x) { return x * RAD_TO_DEG; }
static double _to_radians(double x) { return x * DEG_TO_RAD; }

#define MATH_UNARY(func, name, fn, valid, keep, domain)                          \
    Value func(VM *vm, int argc, Value *argv)                                    \
    {                                                                            \
        return _math_unary(vm, argc, argv, fn, valid, keep, name, domain);       \
    }

#define UNIT_DOMAIN "argument must be in the range [-1, 1]."
#define POSITIVE_DOMAIN "input must be positive."

MATH_UNARY(pi_round, "round", round, NULL, TRUE, NULL)

// Used only for seeding xoshiro32**; it spreads nearby seeds into different internal states.
static uint32_t _splitmix32(uint32_t *seed)
{
    uint32_t z = (*seed += 0x9e3779b9);
    z = (z ^ (z >> 16)) * 0x85ebca6b;
    z = (z ^ (z >> 13)) * 0xc2b2ae35;
    return z ^ (z >> 16);
}

void rng_seed(uint32_t seed)
{
    for (int i = 0; i < 4; i++)
        rng_state[i] = _splitmix32(&seed);
    rng_initialized = 1;
}

// xoshiro32** PRNG step. Fast and deterministic once seeded.
uint32_t xoshiro32(void)
{
    uint32_t *s = rng_state;

    uint32_t result = s[1] * 5;
    result = ((result << 7) | (result >> (32 - 7))) * 9;

    uint32_t t = s[1] << 9;

    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];

    s[2] ^= t;
    s[3] = (s[3] << 11) | (s[3] >> (32 - 11));

    return result;
}

// Returns a floating-point value in [0.0, 1.0). Auto-seeds on first use.
double rand_num()
{
    if (!rng_initialized)
        rng_seed((uint32_t)time(NULL));

    return xoshiro32() / (double)UINT32_MAX;
}

Value pi_seed(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !is_numeric(argv[0]))
        vm_error(vm, "[seed] expects a single numeric argument.");

    rng_seed((uint32_t)as_number(argv[0]));

    return NEW_NIL();
}

// rand() -> float in [0, 1), rand(max) -> integer in [0, max], rand(min, max) -> integer in [min, max].
Value pi_rand(VM *vm, int argc, Value *argv)
{
    if (!rng_initialized)
        rng_seed((uint32_t)time(NULL));

    if (argc == 0)
        return NEW_NUM(rand_num());

    else if (argc == 1 && is_numeric(argv[0]))
    {
        int max = (int)as_number(argv[0]);
        int min = 0;

        if (max < min)
            vm_error(vm, "[rand] max must be >= 0");

        int range = max - min + 1;
        int result = min + (int)(rand_num() * range);
        return NEW_NUM(result);
    }

    else if (argc == 2 && is_numeric(argv[0]) && is_numeric(argv[1]))
    {
        int min = (int)as_number(argv[0]);
        int max = (int)as_number(argv[1]);

        if (min > max)
            vm_error(vm, "[rand] min must not be greater than max");

        int range = max - min + 1;
        int result = min + (int)(rand_num() * range);
        return NEW_NUM(result);
    }

    else
        vm_error(vm, "[rand] expects 0, 1, or 2 numeric arguments.");
    return NEW_NIL();
}

Value pi_RandN(VM *vm, int argc, Value *argv)
{
    if (argc < 1 || !is_numeric(argv[0]))
        vm_error(vm, "[rand_n] expects a single numeric argument representing the size.");

    int size = (int)as_number(argv[0]);
    if (size < 0)
        vm_error(vm, "[rand_n] size must be non-negative.");

    List *list = list_create(sizeof(Value));

    for (int i = 0; i < size; i++)
    {
        double r = (double)rand() / RAND_MAX;
        Value val = NEW_NUM(r);
        _list_add(list, &val);
    }

    PiList *result = (PiList *)new_list(list);
    result->is_numeric = TRUE;

    return NEW_OBJ(result);
}

Value pi_min(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[min] expects numerical values or a list or set of numeric values.");

    if (argc > 0 && IS_TENSOR(argv[0]))
        return tn_min(vm, argc, argv);

    double min_val = 0;
    bool initialized = FALSE;

    if (argc > 1 && is_numeric(argv[0]))
    {
        for (int i = 0; i < argc; i++)
        {
            if (!is_numeric(argv[i]))
                vm_error(vm, "[min] All arguments must be numeric.");

            double num = as_number(argv[i]);
            if (!initialized || num < min_val)
            {
                min_val = num;
                initialized = TRUE;
            }
        }
        return NEW_NUM(min_val);
    }
    else if (IS_LIST(argv[0]))
    {
        List *input = AS_CLIST(argv[0]);

        if (input->size == 0)
            vm_error(vm, "[min] cannot operate on an empty list.");

        for (int i = 0; i < input->size; i++)
        {
            Value item = *(Value *)_list_getAt(input, i);
            if (!is_numeric(item))
                vm_error(vm, "[min] All elements in the list must be numeric.");

            double num = as_number(item);
            if (!initialized || num < min_val)
            {
                min_val = num;
                initialized = TRUE;
            }
        }
    }
    else if (IS_SET(argv[0]))
    {
        PiSet *set = AS_SET(argv[0]);

        if (set_size(set) == 0)
            vm_error(vm, "[min] cannot operate on an empty set.");

        for (int i = 0; i < set_size(set); i++)
        {
            Value actual = set_get(set, i);

            if (!is_numeric(actual))
                vm_error(vm, "[min] All elements in the set must be numeric.");

            double num = as_number(actual);
            if (!initialized || num < min_val)
            {
                min_val = num;
                initialized = TRUE;
            }
        }
    }
    else
        vm_error(vm, "[min] expects a list or set of numeric values.");

    return NEW_NUM(min_val);
}

Value pi_max(VM *vm, int argc, Value *argv)
{
    if (argc == 0)
        vm_error(vm, "[max] expects numerical values or a list or set of numeric values.");

    if (argc > 0 && IS_TENSOR(argv[0]))
        return tn_max(vm, argc, argv);

    double max_val = 0;
    bool initialized = FALSE;
    if (argc > 1 && is_numeric(argv[0]))
    {
        for (int i = 0; i < argc; i++)
        {
            if (!is_numeric(argv[i]))
                vm_error(vm, "[max] All arguments must be numeric.");

            double num = as_number(argv[i]);
            if (!initialized || num > max_val)
            {
                max_val = num;
                initialized = TRUE;
            }
        }
        return NEW_NUM(max_val);
    }
    else if (IS_LIST(argv[0]))
    {
        List *input = AS_CLIST(argv[0]);

        if (input->size == 0)
            vm_error(vm, "[max] cannot operate on an empty list.");

        for (int i = 0; i < input->size; i++)
        {
            Value item = *(Value *)_list_getAt(input, i);
            if (!is_numeric(item))
                vm_error(vm, "[max] All elements in the list must be numeric.");

            double num = as_number(item);
            if (!initialized || num > max_val)
            {
                max_val = num;
                initialized = TRUE;
            }
        }
    }
    else if (IS_SET(argv[0]))
    {
        PiSet *set = AS_SET(argv[0]);

        if (set_size(set) == 0)
            vm_error(vm, "[max] cannot operate on an empty set.");

        for (int i = 0; i < set_size(set); i++)
        {
            Value actual = set_get(set, i);

            if (!is_numeric(actual))
                vm_error(vm, "[max] All elements in the set must be numeric.");

            double num = as_number(actual);
            if (!initialized || num > max_val)
            {
                max_val = num;
                initialized = TRUE;
            }
        }
    }
    else
        vm_error(vm, "[max] expects a list or set of numeric values.");

    return NEW_NUM(max_val);
}

MATH_UNARY(pi_abs, "abs", fabs, NULL, TRUE, NULL)
MATH_UNARY(mt_floor, "floor", floor, NULL, TRUE, NULL)
MATH_UNARY(mt_ceil, "ceil", ceil, NULL, TRUE, NULL)
MATH_UNARY(mt_sqrt, "sqrt", sqrt, NULL, FALSE, NULL)
MATH_UNARY(mt_sin, "sin", sin, NULL, FALSE, NULL)
MATH_UNARY(mt_cos, "cos", cos, NULL, FALSE, NULL)
MATH_UNARY(mt_tan, "tan", tan, NULL, FALSE, NULL)
MATH_UNARY(mt_asin, "asin", asin, _in_unitRange, FALSE, UNIT_DOMAIN)
MATH_UNARY(mt_acos, "acos", acos, _in_unitRange, FALSE, UNIT_DOMAIN)
MATH_UNARY(mt_atan, "atan", atan, NULL, FALSE, NULL)
MATH_UNARY(mt_deg, "deg", _to_degrees, NULL, FALSE, NULL)
MATH_UNARY(mt_rad, "rad", _to_radians, NULL, FALSE, NULL)

Value mt_sum(VM *vm, int argc, Value *argv)
{
    /* Same arguments as tensor.sum, so axis works too. */
    if (argc > 0 && IS_TENSOR(argv[0]))
        return tn_sum(vm, argc, argv);

    if (argc == 0 || !IS_LIST(argv[0]))
        vm_error(vm, "[sum] expects a single list of numeric values.");

    List *input = AS_CLIST(argv[0]);
    double total = 0.0;

    for (int i = 0; i < input->size; i++)
    {
        Value item = *(Value *)_list_getAt(input, i);
        if (!is_numeric(item))
            vm_error(vm, "[sum] All elements in the list must be numeric.");
        total += as_number(item);
    }

    return NEW_NUM(total);
}

MATH_UNARY(mt_exp, "exp", exp, NULL, FALSE, NULL)
MATH_UNARY(mt_log2, "log2", log2, _is_positive, FALSE, POSITIVE_DOMAIN)
MATH_UNARY(mt_log10, "log10", log10, _is_positive, FALSE, POSITIVE_DOMAIN)

Value pi_pow(VM *vm, int argc, Value *argv)
{
    if (argc < 2)
        vm_error(vm, "[pow] expects exactly two arguments: base and exponent.");

    if (IS_TENSOR(argv[0]) || IS_TENSOR(argv[1]))
        return tn_pow(vm, argc, argv);

    Value base = argv[0];
    Value exponent = argv[1];

    if (!is_numeric(exponent))
        vm_error(vm, "[pow] The exponent must be a numeric value.");

    double exp_num = as_number(exponent);

    if (is_numeric(base))
    {
        double base_num = as_number(base);
        return NEW_NUM(pow(base_num, exp_num));
    }
    else if (IS_LIST(base))
    {
        List *input = AS_CLIST(base);
        List *result = list_create(sizeof(Value));

        for (int i = 0; i < input->size; i++)
        {
            Value item = *(Value *)_list_getAt(input, i);

            if (!is_numeric(item))
                vm_error(vm, "[pow] All elements in the base list must be numeric.");

            double val = as_number(item);
            double pow_val = pow(val, exp_num);
            Value v = NEW_NUM(pow_val);
            _list_add(result, &v);
        }

        PiList *list = (PiList *)new_list(result);
        list->is_numeric = TRUE;

        return NEW_OBJ(list);
    }
    else
        vm_error(vm, "[pow] The base argument must be a numeric value or a list of numeric values.");
    return NEW_NIL();
}

MATH_UNARY(mt_logE, "logE", log, NULL, FALSE, NULL)

Value mt_linspace(VM *vm, int argc, Value *argv)
{
    if (argc < 3 || !is_numeric(argv[0]) || !is_numeric(argv[1]) || !is_numeric(argv[2]))
        vm_error(vm, "[linspace] expects three numeric arguments: start, end, and count.");

    double start = as_number(argv[0]);
    double end = as_number(argv[1]);
    int count = (int)as_number(argv[2]);

    if (count <= 0)
        vm_error(vm, "[linspace] count must be a positive integer.");

    List *list = list_create(sizeof(Value));

    if (count == 1)
    {
        Value val = NEW_NUM(start);
        _list_add(list, &val);
    }
    else
    {
        double step = (end - start) / (count - 1);
        for (int i = 0; i < count; i++)
        {
            double val = start + i * step;
            Value v = NEW_NUM(val);
            _list_add(list, &v);
        }
    }

    PiList *result = (PiList *)new_list(list);
    result->is_numeric = TRUE;

    return NEW_OBJ(result);
}

// Produces values in [start, end), matching Python/NumPy arange semantics.
Value mt_arange(VM *vm, int argc, Value *argv)
{
    if (argc < 2 || !is_numeric(argv[0]) || !is_numeric(argv[1]) || (argc >= 3 && !is_numeric(argv[2])))
        vm_error(vm, "[arange] expects 2 or 3 numeric arguments: start, end, and optional step.");

    double start = as_number(argv[0]);
    double end = as_number(argv[1]);
    double step = (argc >= 3) ? as_number(argv[2]) : 1.0;

    if (step <= 0)
        vm_error(vm, "[arange] step must be a positive number.");

    List *list = list_create(sizeof(Value));

    for (double val = start; val < end; val += step)
    {
        Value v = NEW_NUM(val);
        _list_add(list, &v);
    }

    PiList *result = (PiList *)new_list(list);
    result->is_numeric = TRUE;

    return NEW_OBJ(result);
}

// Module definition
static BuiltinConst math_consts[] = {
    {"PI", {VAL_NUM, {.number = PI}}},
    {"E", {VAL_NUM, {.number = E}}},
    {"TAU", {VAL_NUM, {.number = TAU}}},
    {"PHI", {VAL_NUM, {.number = PHI}}},
    {"NaN", {VAL_NUM, {.number = NAN}}},
    {"INF", {VAL_NUM, {.number = INFINITY}}},
};

static BuiltinFunc math_funcs[] = {
    {"floor", mt_floor},
    {"ceil", mt_ceil},
    {"sqrt", mt_sqrt},
    {"sin", mt_sin},
    {"cos", mt_cos},
    {"tan", mt_tan},
    {"asin", mt_asin},
    {"acos", mt_acos},
    {"atan", mt_atan},
    {"deg", mt_deg},
    {"rad", mt_rad},
    {"sum", mt_sum},
    {"exp", mt_exp},
    {"log2", mt_log2},
    {"log10", mt_log10},
    {"logE", mt_logE},
    {"linspace", mt_linspace},
    {"arange", mt_arange}};

DEFINE_BUILTIN_MODULE(module_math, "math", math_funcs, math_consts);