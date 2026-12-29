# runtime Module

The `runtime` module exposes information about the current Pilang process. Its
submodules provide module loading, a source registry, garbage collection, memory
estimates, and VM inspection. Import each submodule before using it:

```swift
import runtime
import runtime.modules
import runtime.gc
import runtime.memory
import runtime.vm
import runtime.bundle
```

## Runtime information

| Property | Description |
| --- | --- |
| `runtime.version` | Pilang version string. |
| `runtime.platform` | Platform string, such as `"Windows"`, `"Linux"`, or `"Emscripten"`. |
| `runtime.arch` | Architecture string: `"x86_64"`, `"aarch64"`, `"wasm"`, or `"unknown"`. |
| `runtime.executable` | Path of the running executable, or `nil` when unavailable. |
| `runtime.build` | `"debug"` or `"release"`. |
| `runtime.debug` | `true` for a debug build; otherwise `false`. |
| `runtime.args` | List of command-line argument strings available to the program. |

```swift
import runtime

println("Pilang: ", runtime.version)
println("Platform: ", runtime.platform, " / ", runtime.arch)
println("Executable: ", runtime.executable)
println("Build: ", runtime.build, ", debug: ", runtime.debug)
println("Arguments: ", runtime.args)
```

## Module objects

The `module` variable describes the current module. Imported modules have the
same properties:

| Property | Description |
| --- | --- |
| `name` | Logical module name. |
| `path` | Directory used as the module's path; built-ins use a marker such as `"<builtin>"`. |
| `file` | Absolute source-file path, or `nil` for built-ins and modules without a source file. |
| `exports` | Map of exported members. |
| `is_main` | Whether the module is the entry point. |
| `builtin` | Whether it is a built-in module. |
| `loaded` | Whether module execution has completed. |

The entry-point module is marked loaded from the start of execution so that
imports cannot re-enter it.

`mod.get(name, default=nil)` returns a public export or the fallback if it is
absent. `mod.has(name)` returns whether a public export exists. The name must
be a string; names beginning with `_` are private and cause an error. Both
methods accept named arguments.

```swift
import math

println("Entry file: ", module.file)
println("Is entry point: ", module.is_main)
println("Math is built-in: ", math.builtin)
println("PI exists: ", math.has("PI"))
println("PI: ", math.get("PI"))
println("Missing: ", math.get(name="missing", default="not found"))
```

An exported member named `get` or `has` takes precedence over the corresponding
method. For example, `bundle.get` is the bundle function below. The built-in
`runtime.modules` module also exports a function called `loaded`, so
`modules.loaded()` accesses that function rather than the usual boolean
`loaded` property. Use `modules.is_loaded("runtime.modules")` to check its
loading state.

## `runtime.modules`

```swift
import runtime.modules
```

| Function | Result |
| --- | --- |
| `modules.load(name)` | Loads a module by name and returns its module object. A module that cannot be loaded causes an error. |
| `modules.resolve(name)` | Returns a resolved source path, `"<builtin>"` for a built-in, or `nil` if unresolved. |
| `modules.find(name)` | Returns a cached module object, including one still loading, or `nil`. It does not load the module. |
| `modules.loaded()` | Returns a list of loaded module objects. |
| `modules.paths()` | Returns the current module path, working directory, and candidate ancestor `libs` directories. |
| `modules.is_loaded(name)` | Returns `true` if the cached module has completed loading. |
| `modules.is_builtin(name)` | Returns whether the name identifies a built-in module. |

```swift
import runtime.modules

println("Math is built-in: ", modules.is_builtin("math"))
println("Math resolution: ", modules.resolve("math"))
let math_module = modules.load("math")
println("Math is loaded: ", modules.is_loaded("math"))
println("Cached module: ", modules.find("math"))
println("PI: ", math_module.get("PI"))
println("Search paths: ", modules.paths())
for loaded_module in modules.loaded() {
    println(loaded_module.name)
}
```

Paths depend on the running program and working directory. A resolved path
does not itself load the module.

## `runtime.bundle`

The bundle registry can hold source text under an ID and load it as a module.
It is a runtime API; the minifier preserves imports and does not use this
registry to embed modules. A registered module may still import other modules
or access files. For standalone Windows applications, see the
[packaging system](../../13.%20Advanced%20Topics/13.5-packaging-system.md).

```swift
import runtime.bundle

bundle.register("example:math", "virtual/math.pi", "let answer = 42;")
println(bundle.has("example:math"))       // true
println(bundle.info("example:math"))      // loaded is false

let example = bundle.load("example:math", "example_math")
println(bundle.get(example, "answer"))     // 42
println(bundle.default(example, "absent") == example) // true
println(bundle.info("example:math").loaded) // true
println(bundle.list())
```

| Function | Behavior |
| --- | --- |
| `bundle.register(id, path, source)` | Registers three strings and returns `nil`. Repeating the same registration is allowed; a different path or source for an existing ID causes an error. |
| `bundle.load(id, name)` | Compiles and executes the registered source on first load, returning a module. Later loads of that ID return the cached module. An unknown ID causes an error. |
| `bundle.get(mod, name)` | Returns the public export, or `nil` if absent. |
| `bundle.default(mod, name)` | Returns the public export if it exists; otherwise returns the module object. |
| `bundle.all(mod)` | Copies public exports into the current VM's globals, replacing matching global names, and returns `nil`. |
| `bundle.has(id)` | Returns whether the ID is registered. |
| `bundle.list()` | Returns a list of registered IDs. |
| `bundle.info(id)` | Returns a map with `id`, `path`, and `loaded`, or `nil` for an unknown ID. |

`path` supplies source-path metadata and a base for module resolution; loading
the registered source itself does not read that file. `bundle.get` and
`bundle.default` reject private names beginning with `_`.

## `runtime.gc`

```swift
import runtime.gc
```

| Function | Behavior |
| --- | --- |
| `gc.collect()` | Performs a collection even if automatic collection is disabled; returns `true`. |
| `gc.enable()` | Enables automatic collection and returns `true`. |
| `gc.disable()` | Disables automatic collection and returns `false`. |
| `gc.is_enabled()` | Returns whether automatic collection is enabled. |
| `gc.threshold()` | Returns the current collection threshold in bytes. |
| `gc.threshold(bytes)` | Sets the threshold to a positive integer number of bytes and returns it. |
| `gc.threashold(...)` | Alias for `gc.threshold(...)`. |
| `gc.stats()` | Returns a map with `enabled`, `bytes`, `threshold`, and `collections`. |

```swift
import runtime.gc

println("Automatic GC: ", gc.is_enabled())
println("Threshold: ", gc.threshold())
gc.disable()
gc.collect() // Explicit collection still works while disabled.
println("Collections: ", gc.stats().collections)
gc.enable()
```

Use `gc.threshold(50000000)` to set a 50,000,000-byte threshold. Disabling
automatic collection allows unused objects to accumulate until collection is
run manually or enabled again.

## `runtime.memory`

```swift
import runtime.memory

let values = [1, 2, 3]
println("Tracked bytes: ", memory.usage())
println("Peak tracked bytes: ", memory.peak())
println("List size: ", memory.sizeof(values))
println("Tracked objects: ", memory.objects())
println("Snapshot: ", memory.stats())
```

| Function | Result |
| --- | --- |
| `memory.usage()` | Current estimated garbage-collector-tracked bytes, after a recount. |
| `memory.peak()` | Highest tracked byte count observed by allocation and recount events. |
| `memory.sizeof(value)` | Estimated bytes for the value or object. |
| `memory.objects()` | Number of tracked objects. |
| `memory.stats()` | Map containing `usage`, `peak`, and `objects`. |

These values are estimates of memory tracked by Pilang's garbage collector,
not the total process memory or an exact record of every allocation peak.
Creating the snapshots can itself allocate objects.

## `runtime.vm`

```swift
import runtime.vm

fun add_one(value) {
    return value + 1
}

println("VM: ", vm.stats())
println("Stack: ", vm.stack())
println("Frames: ", vm.trace())
for instruction in vm.dis(add_one) {
    println(instruction.offset, ": ", instruction.opcode, " ", instruction.operands)
}
println("Return opcode: ", vm.opcodes()["RETURN_VALUE"])
```

| Function | Result |
| --- | --- |
| `vm.stats()` | Map with `pc`, `stack_size`, `frame_count`, `instructions`, and `running`. |
| `vm.stack()` | List snapshot of values on the VM stack. |
| `vm.trace()` | List of frame maps containing `function` and `pc`, including the current frame. |
| `vm.dis(function)` | List of instruction maps containing `offset`, `opcode`, and raw operand bytes in `operands`. The argument must be a Pilang bytecode function, not a native built-in. |
| `vm.opcodes()` | Map from opcode names to their numeric values. |

VM snapshots and bytecode are implementation details and can vary between
builds or as the runtime changes.
