#include "pi_builtin.h"
#include "pi_col.h"
#include "tensor/tn_create.h"
#include "../pi_value.h"
#include "../pi_module.h"

BuiltinConst builtin_constants[] = {
    {"INF", NEW_NUM(INFINITY)},
    {"NAN", NEW_NUM(NAN)},

};
int BUILTIN_CONST_COUNT = sizeof(builtin_constants) / sizeof(BuiltinConst);

BuiltinFunc builtin_functions[] = {

    // Time
    {"sleep", pi_sleep},
    {"time", _pi_time},

    // IO
    {"println", pi_println},
    {"print", pi_print},
    {"printf", pi_printf},
    {"format", io_format},
    {"log", pi_log},
    {"input", pi_input},

    // Math
    {"abs", pi_abs},
    {"min", pi_min},
    {"max", pi_max},
    {"pow", pi_pow},
    {"round", pi_round},
    {"seed", pi_seed},
    {"rand", pi_rand},
    {"rand_n", pi_RandN},

    // String
    {"char", pi_char},
    {"ord", pi_ord},
    {"trim", pi_trim},
    {"upper", pi_upper},
    {"lower", pi_lower},

    // System
    {"error", pi_error},
    {"assert", pi_assert},
    {"zen", pi_zen},

    // Type
    {"type", _pi_type},
    {"is_num", pi_isNum},
    {"is_str", pi_isStr},
    {"is_bool", pi_isBool},
    {"is_list", pi_isList},
    {"is_map", pi_isMap},
    {"num", pi_num},
    {"int", tp_int},
    {"str", pi_str},
    {"bool", pi_bool},
    {"list", pi_list},
    {"tensor", tn_tensor},

    // Collections
    {"push", pi_push},
    {"pop", pi_pop},
    {"peek", pi_peek},
    {"empty", pi_empty},
    {"insert", pi_insert},
    {"remove", pi_remove},
    {"slice", pi_slice},
    {"len", pi_len},
    {"tuple", pi_tuple},
    {"contains", cl_contains},
    {"index", cl_indexOf},
    {"count", cl_count},
    {"concat", cl_concat},
    {"repeat", cl_repeat},
    {"range", pi_range},
    {"copy", pi_copy},
    {"sort", pi_sort},
    {"sum", pi_sum},
    {"any", pi_any},
    {"all", pi_all},
    {"enumerate", pi_enumerate},
    {"zip", cl_zip},
    {"join", pi_join},

    // set operations
    {"set", _pi_set},
    {"union", pi_union},
    {"intersection", pi_intersection},
    {"difference", pi_difference},
    {"symmetric_diff", pi_symmetricDiff},
    {"issubset", pi_issubset},
    {"issuperset", pi_issuperset},
    {"isdisjoint", pi_isdisjoint},

    // Functional
    {"map", _pi_map},
    {"filter", pi_filter},
    {"reduce", pi_reduce},
    {"find", pi_find},

    // Iteration
    {"iter", pi_iter},
    {"next", pi_nextValue},

    // Object
    {"clone", pi_clone},
    {"id", pi_id},
    {"values", pi_values},
    {"keys", pi_keys},

};

int BUILTIN_FUNC_COUNT = sizeof(builtin_functions) / sizeof(BuiltinFunc);

BuiltinModule *builtin_modules[] = {
    &module_sys,
    &module_math,
    &module_stats,
    &module_string,
    &module_io,
    &module_fs,
    &module_col,
    &module_func,
    &module_time,
    &module_type,
    &module_random,
    &module_lang,
    &module_loon,
#ifndef __EMSCRIPTEN__
    &module_netSocket,
    &module_os,
    &module_plot,
#endif
    &module_draw,
#ifndef __EMSCRIPTEN__
    &module_draw3d,
#endif
    &module_plot3d,
    &module_image,
    &module_imageFilters,
    &module_imageColor,
    &module_audio,
    &module_tensor,
    &module_tensorNN,
    &module_tensorMath,
    &module_tensorRandom,
    &module_tensorLinalg,
    &module_tensorStats,
    &module_tensorType,
    &module_runtime,
    &module_runtimeBundle,
    &module_runtimeModules,
    &module_runtimeGc,
    &module_runtimeMemory,
    &module_runtimeVm,

};

int BUILTIN_MODULE_COUNT = sizeof(builtin_modules) / sizeof(BuiltinModule *);
