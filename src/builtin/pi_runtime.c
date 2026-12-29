#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

#include "pi_runtime.h"
#include "pi_builtin.h"
#include "pi_sys.h"
#include "../gc.h"
#include "../pi_func.h"
#include "../pi_opcode.h"
#include "../pi_compiler.h"

static Value rt_string(VM *vm, const char *text)
{
    return NEW_OBJ(add_obj(vm, new_pistring(strdup(text))));
}

static PiMap *rt_map(VM *vm)
{
    return (PiMap *)add_obj(vm, new_map(ht_create(sizeof(Value))));
}

static void rt_put(VM *vm, PiMap *map, const char *key, Value value)
{
    map_set(map, rt_string(vm, key), value);
}

static Value rt_list(VM *vm, List *items)
{
    return NEW_OBJ(add_obj(vm, new_list(items)));
}

static void rt_add(List *items, Value value)
{
    _list_add(items, &value);
}

static const char *rt_argName(VM *vm, int argc, Value *argv, const char *operation)
{
    if (argc != 1 || !IS_STRING(argv[0]))
        vm_errorf(vm, "[%s] expects one string argument.", operation);
    return AS_CSTRING(argv[0]);
}

static Value rt_bundleHas(VM *vm, int argc, Value *argv)
{
    const char *id = rt_argName(vm, argc, argv, "bundle.has");
    size_t length = strlen(id) + sizeof("@bundle:source:");
    char *key = malloc(length);
    if (!key)
        vm_error(vm, "Out of memory.");
    snprintf(key, length, "@bundle:source:%s", id);
    bool found = ht_has(vm->modules, key);
    free(key);
    return NEW_BOOL(found);
}

static Value rt_bundleList(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[bundle.list] expects no arguments.");
    List *items = list_create(sizeof(Value));
    HT_Iterator it = _ht_iterator(vm->modules);
    const char *prefix = "@bundle:source:";
    while (_ht_next(&it))
        if (strncmp(it.key, prefix, strlen(prefix)) == 0)
            rt_add(items, rt_string(vm, it.key + strlen(prefix)));
    return rt_list(vm, items);
}

static Value rt_bundleInfo(VM *vm, int argc, Value *argv)
{
    const char *id = rt_argName(vm, argc, argv, "bundle.info");
    size_t length = strlen(id) + sizeof("@bundle:module:");
    char *key = malloc(length);
    if (!key)
        vm_error(vm, "Out of memory.");
    snprintf(key, length, "@bundle:path:%s", id);
    Value *path = _ht_get(vm->modules, key);
    if (!path)
    {
        free(key);
        return NEW_NIL();
    }
    Value saved_path = *path;
    snprintf(key, length, "@bundle:module:%s", id);
    Value *loaded = _ht_get(vm->modules, key);
    bool is_loaded = loaded && IS_MODULE(*loaded) && AS_MODULE(*loaded)->state == MODULE_LOADED;
    free(key);
    PiMap *info = rt_map(vm);
    rt_put(vm, info, "id", argv[0]);
    rt_put(vm, info, "path", saved_path);
    rt_put(vm, info, "loaded", NEW_BOOL(is_loaded));
    return NEW_OBJ(info);
}

static ObjModule *rt_findModule(VM *vm, const char *name)
{
    HT_Iterator it = _ht_iterator(vm->modules);
    while (_ht_next(&it))
    {
        Value *value = (Value *)it.value;
        if (value && IS_MODULE(*value))
        {
            ObjModule *module = AS_MODULE(*value);
            if (strcmp(it.key, name) == 0 || (module->name && strcmp(module->name, name) == 0))
                return module;
        }
    }
    return NULL;
}

static Value rt_modulesLoad(VM *vm, int argc, Value *argv)
{
    return load_module(vm, rt_argName(vm, argc, argv, "modules.load"));
}

static Value rt_modulesResolve(VM *vm, int argc, Value *argv)
{
    const char *name = rt_argName(vm, argc, argv, "modules.resolve");
    char *resolved = module_resolvePath(vm, name);
    if (!resolved)
        return module_isBuiltin(name) ? rt_string(vm, "<builtin>") : NEW_NIL();
    Value result = rt_string(vm, resolved);
    free(resolved);
    return result;
}

static Value rt_modulesFind(VM *vm, int argc, Value *argv)
{
    ObjModule *module = rt_findModule(vm, rt_argName(vm, argc, argv, "modules.find"));
    return module ? NEW_OBJ(module) : NEW_NIL();
}

static Value rt_modulesLoaded(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[modules.loaded] expects no arguments.");
    List *items = list_create(sizeof(Value));
    HT_Iterator it = _ht_iterator(vm->modules);
    while (_ht_next(&it))
    {
        Value *value = (Value *)it.value;
        if (value && IS_MODULE(*value) && AS_MODULE(*value)->state == MODULE_LOADED)
            rt_add(items, *value);
    }
    return rt_list(vm, items);
}

static Value rt_modulesPaths(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[modules.paths] expects no arguments.");
    List *items = list_create(sizeof(Value));
    const char *base = vm->current_path ? vm->current_path : ".";
    rt_add(items, rt_string(vm, base));
    char cwd[4096];
    if (getcwd(cwd, sizeof(cwd)))
    {
        rt_add(items, rt_string(vm, cwd));
        bool absolute = base[0] == '/' || base[0] == '\\';
#ifdef _WIN32
        absolute = absolute || (strlen(base) > 1 && base[1] == ':');
#endif
        char directory[4096];
        int written = absolute ? snprintf(directory, sizeof(directory), "%s", base) : snprintf(directory, sizeof(directory), "%s/%s", cwd, base);
        if (written >= 0 && (size_t)written < sizeof(directory))
        {
            for (;;)
            {
                char library[4096];
                written = snprintf(library, sizeof(library), "%s/libs", directory);
                if (written >= 0 && (size_t)written < sizeof(library))
                    rt_add(items, rt_string(vm, library));
                size_t length = strlen(directory);
                while (length > 0 && (directory[length - 1] == '/' || directory[length - 1] == '\\'))
                    length--;
                while (length > 0 && directory[length - 1] != '/' && directory[length - 1] != '\\')
                    length--;
                if (length == 0)
                    break;
                if (length > 1)
                    length--;
                directory[length] = '\0';
            }
        }
    }
    return rt_list(vm, items);
}

static Value rt_modulesIsLoaded(VM *vm, int argc, Value *argv)
{
    ObjModule *module = rt_findModule(vm, rt_argName(vm, argc, argv, "modules.is_loaded"));
    return NEW_BOOL(module && module->state == MODULE_LOADED);
}

static Value rt_modulesIsBuiltin(VM *vm, int argc, Value *argv)
{
    return NEW_BOOL(module_isBuiltin(rt_argName(vm, argc, argv, "modules.is_builtin")));
}

static Value rt_gcCollect(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[gc.collect] expects no arguments.");
    vm_collectGarbage(vm);
    return NEW_BOOL(TRUE);
}

static Value rt_gcEnable(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[gc.enable] expects no arguments.");
    vm->gc_enabled = TRUE;
    if (vm->gc_bytes >= vm->next_gc_bytes)
        vm->gc_requested = TRUE;
    return NEW_BOOL(TRUE);
}

static Value rt_gcDisable(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[gc.disable] expects no arguments.");
    vm->gc_enabled = FALSE;
    vm->gc_requested = FALSE;
    return NEW_BOOL(FALSE);
}

static Value rt_gcEnabled(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[gc.is_enabled] expects no arguments.");
    return NEW_BOOL(vm->gc_enabled);
}

static Value rt_gcThreshold(VM *vm, int argc, Value *argv)
{
    if (argc > 1 || (argc == 1 && (!IS_NUM(argv[0]) || !isfinite(AS_NUM(argv[0])) ||
                                   AS_NUM(argv[0]) < 1 || AS_NUM(argv[0]) >= (double)SIZE_MAX ||
                                   floor(AS_NUM(argv[0])) != AS_NUM(argv[0]))))
        vm_error(vm, "[gc.threshold] expects an optional positive integer number of bytes.");
    if (argc == 1)
    {
        vm->gc_threshold_override = (size_t)AS_NUM(argv[0]);
        vm->next_gc_bytes = vm->gc_threshold_override;
        vm->gc_requested = vm->gc_enabled && vm->gc_bytes >= vm->next_gc_bytes;
    }
    return NEW_NUM((double)vm->next_gc_bytes);
}

static Value rt_gcStats(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[gc.stats] expects no arguments.");
    PiMap *stats = rt_map(vm);
    rt_put(vm, stats, "enabled", NEW_BOOL(vm->gc_enabled));
    rt_put(vm, stats, "bytes", NEW_NUM((double)vm->gc_bytes));
    rt_put(vm, stats, "threshold", NEW_NUM((double)vm->next_gc_bytes));
    rt_put(vm, stats, "collections", NEW_NUM((double)vm->gc_collections));
    return NEW_OBJ(stats);
}

static Value rt_memoryUsage(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[memory.usage] expects no arguments.");
    vm->gc_bytes = gc_recountBytes(vm);
    if (vm->gc_bytes > vm->gc_peak_bytes)
        vm->gc_peak_bytes = vm->gc_bytes;
    return NEW_NUM((double)vm->gc_bytes);
}

static Value rt_memoryPeak(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[memory.peak] expects no arguments.");
    return NEW_NUM((double)vm->gc_peak_bytes);
}

static Value rt_memorySizeof(VM *vm, int argc, Value *argv)
{
    if (argc != 1)
        vm_error(vm, "[memory.sizeof] expects one value.");
    return NEW_NUM((double)(IS_OBJ(argv[0]) ? gc_objectBytes(AS_OBJ(argv[0])) : sizeof(Value)));
}

static Value rt_memoryObjects(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[memory.objects] expects no arguments.");
    return NEW_NUM(vm->obj_count);
}

static Value rt_memoryStats(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[memory.stats] expects no arguments.");
    size_t usage = gc_recountBytes(vm);
    vm->gc_bytes = usage;
    if (usage > vm->gc_peak_bytes)
        vm->gc_peak_bytes = usage;
    PiMap *stats = rt_map(vm);
    rt_put(vm, stats, "usage", NEW_NUM((double)usage));
    rt_put(vm, stats, "peak", NEW_NUM((double)vm->gc_peak_bytes));
    rt_put(vm, stats, "objects", NEW_NUM(vm->obj_count));
    return NEW_OBJ(stats);
}

static Value rt_vmStats(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[vm.stats] expects no arguments.");
    PiMap *stats = rt_map(vm);
    rt_put(vm, stats, "pc", NEW_NUM(vm->pc));
    rt_put(vm, stats, "stack_size", NEW_NUM(vm->sp));
    rt_put(vm, stats, "frame_count", NEW_NUM(vm->frame_sp));
    rt_put(vm, stats, "instructions", NEW_NUM(vm->ip));
    rt_put(vm, stats, "running", NEW_BOOL(vm->running));
    return NEW_OBJ(stats);
}

static Value rt_vmStack(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[vm.stack] expects no arguments.");
    List *items = list_create(sizeof(Value));
    for (int i = 0; i < vm->sp; i++)
        rt_add(items, vm->stack[i]);
    return rt_list(vm, items);
}

static Value rt_vmTrace(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[vm.trace] expects no arguments.");
    List *items = list_create(sizeof(Value));
    for (int i = 0; i < vm->frame_sp; i++)
    {
        Frame *frame = &vm->frames[i];
        PiMap *item = rt_map(vm);
        rt_put(vm, item, "function", rt_string(vm, frame->function ? frame->function->name : "<main>"));
        rt_put(vm, item, "pc", NEW_NUM(frame->pc));
        rt_add(items, NEW_OBJ(item));
    }
    PiMap *current = rt_map(vm);
    Function *function = vm->function ? (Function *)vm->function : NULL;
    rt_put(vm, current, "function", rt_string(vm, function ? function->name : "<main>"));
    rt_put(vm, current, "pc", NEW_NUM(vm->pc));
    rt_add(items, NEW_OBJ(current));
    return rt_list(vm, items);
}

static Value rt_vmOpcodes(VM *vm, int argc, Value *argv)
{
    (void)argv;
    if (argc != 0)
        vm_error(vm, "[vm.opcodes] expects no arguments.");
    PiMap *result = rt_map(vm);
    for (int i = 0; i <= UINT8_MAX; i++)
    {
        const char *name = pi_opcodeName((uint8_t)i);
        if (name)
            rt_put(vm, result, name, NEW_NUM(i));
    }
    return NEW_OBJ(result);
}

static Value rt_vmDis(VM *vm, int argc, Value *argv)
{
    if (argc != 1 || !IS_FUN(argv[0]) || FUNC_HAS_FLAG(AS_FUN(argv[0]), FUNC_NATIVE) || !AS_FUN(argv[0])->body)
        vm_error(vm, "[vm.dis] expects a Pilang bytecode function.");
    List *code = AS_FUN(argv[0])->body->data;
    const uint8_t *bytes = (const uint8_t *)code->data;
    List *items = list_create(sizeof(Value));
    for (int offset = 0; offset < code->size;)
    {
        uint8_t op = bytes[offset];
        int count = _operand_count(op);
        if (offset + count >= code->size)
            vm_error(vm, "[vm.dis] truncated bytecode.");
        const char *name = pi_opcodeName(op);
        PiMap *item = rt_map(vm);
        rt_put(vm, item, "offset", NEW_NUM(offset));
        rt_put(vm, item, "opcode", rt_string(vm, name ? name : "UNKNOWN"));
        List *operands = list_create(sizeof(Value));
        for (int i = 0; i < count; i++)
            rt_add(operands, NEW_NUM(bytes[offset + i + 1]));
        rt_put(vm, item, "operands", rt_list(vm, operands));
        rt_add(items, NEW_OBJ(item));
        offset += count + 1;
    }
    return rt_list(vm, items);
}

static BuiltinFunc bundle_funcs[] = {
    {"register", pi_bundleRegister},
    {"load", pi_bundleLoad},
    {"get", pi_bundleGet},
    {"default", pi_bundleDefault},
    {"all", pi_bundleAll},
    {"has", rt_bundleHas},
    {"list", rt_bundleList},
    {"info", rt_bundleInfo},
};
static BuiltinFunc modules_funcs[] = {
    {"load", rt_modulesLoad},
    {"resolve", rt_modulesResolve},
    {"find", rt_modulesFind},
    {"loaded", rt_modulesLoaded},
    {"paths", rt_modulesPaths},
    {"is_loaded", rt_modulesIsLoaded},
    {"is_builtin", rt_modulesIsBuiltin},
};
static BuiltinFunc gc_funcs[] = {
    {"collect", rt_gcCollect},
    {"enable", rt_gcEnable},
    {"disable", rt_gcDisable},
    {"is_enabled", rt_gcEnabled},
    {"stats", rt_gcStats},
    {"threshold", rt_gcThreshold},
    {"threashold", rt_gcThreshold},
};
static BuiltinFunc memory_funcs[] = {
    {"usage", rt_memoryUsage},
    {"peak", rt_memoryPeak},
    {"sizeof", rt_memorySizeof},
    {"objects", rt_memoryObjects},
    {"stats", rt_memoryStats},
};
static BuiltinFunc vm_funcs[] = {
    {"stats", rt_vmStats},
    {"stack", rt_vmStack},
    {"trace", rt_vmTrace},
    {"dis", rt_vmDis},
    {"opcodes", rt_vmOpcodes},
};

#define RUNTIME_MODULE(var, module_name, funcs) \
    BuiltinModule var = {module_name, funcs, (int)(sizeof(funcs) / sizeof((funcs)[0])), NULL, 0}

BuiltinModule module_runtime = {"runtime", NULL, 0, NULL, 0};
RUNTIME_MODULE(module_runtimeBundle, "runtime.bundle", bundle_funcs);
RUNTIME_MODULE(module_runtimeModules, "runtime.modules", modules_funcs);
RUNTIME_MODULE(module_runtimeGc, "runtime.gc", gc_funcs);
RUNTIME_MODULE(module_runtimeMemory, "runtime.memory", memory_funcs);
RUNTIME_MODULE(module_runtimeVm, "runtime.vm", vm_funcs);

void runtime_populate(VM *vm, ObjModule *module)
{
    PiMap *exports = module->exports;
    rt_put(vm, exports, "version", rt_string(vm, PI_VERSION));
    Value platform = sy_platform(vm, 0, NULL);
    add_obj(vm, AS_OBJ(platform));
    rt_put(vm, exports, "platform", platform);
#if defined(__wasm__)
    const char *arch = "wasm";
#elif defined(__x86_64__) || defined(_M_X64)
    const char *arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    const char *arch = "aarch64";
#else
    const char *arch = "unknown";
#endif
    rt_put(vm, exports, "arch", rt_string(vm, arch));
    char executable[4096];
#ifdef _WIN32
    DWORD length = GetModuleFileNameA(NULL, executable, sizeof(executable));
    Value executable_value = length > 0 && length < sizeof(executable) ? rt_string(vm, executable) : NEW_NIL();
#elif defined(__linux__)
    ssize_t length = readlink("/proc/self/exe", executable, sizeof(executable) - 1);
    if (length >= 0)
        executable[length] = '\0';
    Value executable_value = length >= 0 ? rt_string(vm, executable) : NEW_NIL();
#else
    Value executable_value = NEW_NIL();
#endif
    rt_put(vm, exports, "executable", executable_value);
#ifdef DEBUG_BUILD
    rt_put(vm, exports, "build", rt_string(vm, "debug"));
    rt_put(vm, exports, "debug", NEW_BOOL(TRUE));
#else
    rt_put(vm, exports, "build", rt_string(vm, "release"));
    rt_put(vm, exports, "debug", NEW_BOOL(FALSE));
#endif
    rt_put(vm, exports, "args", sy_argv(vm, 0, NULL));
}
