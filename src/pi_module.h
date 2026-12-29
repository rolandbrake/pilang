#ifndef PI_MODULE_H
#define PI_MODULE_H

#include <stdbool.h>

#include "pi_vm.h"
#include "pi_value.h"
#include "pi_object.h"
#include "builtin/pi_builtin.h"

typedef enum
{
    MODULE_UNLOADED,
    MODULE_LOADING,
    MODULE_LOADED,
} ModuleState;

typedef struct ObjModule
{

    Object object;
    char *name;
    char *path;
    char *file;

    bool builtin;
    bool is_main;
    ModuleState state;
    PiMap *exports;
    List *code;
    List *constants;
    List *names;
    HT_Table *instrs;
    HT_Table *globals;
    size_t source_size;
    uint64_t source_hash;

} ObjModule;

Object *new_module(VM *vm, const char *name, const char *path, bool builtin, bool is_main);
void module_setFile(ObjModule *module, const char *file);
Value pi_moduleGet(VM *vm, int argc, Value *argv);
Value pi_moduleHas(VM *vm, int argc, Value *argv);
BuiltinModule *new_builtinModule(const char *name, BuiltinFunc *functions, int func_count, BuiltinConst *consts, int const_count);
Value load_module(VM *vm, const char *name);
Value pi_bundleRegister(VM *vm, int argc, Value *argv);
Value pi_bundleLoad(VM *vm, int argc, Value *argv);
Value pi_bundleGet(VM *vm, int argc, Value *argv);
Value pi_bundleDefault(VM *vm, int argc, Value *argv);
Value pi_bundleAll(VM *vm, int argc, Value *argv);
bool module_isBuiltin(const char *name);
char *module_resolvePath(VM *vm, const char *name);
char *module_resolvePathFrom(const char *base, const char *name);

#endif // PI_MODULE_H
