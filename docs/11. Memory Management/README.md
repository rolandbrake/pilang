# 11. Memory Management

Pilang manages heap objects automatically with garbage collection. You do not
manually free strings, lists, maps, functions, tensors, modules, or class
instances.

The practical rule is simple: an object stays alive while it can still be reached
from running code, globals, modules, closures, or other live objects. Once it is
unreachable, the garbage collector may reclaim it.

## Sections

- [11.1 Garbage Collection](11.1-garbage-collection.md)
- [11.2 Object Lifetime](11.2-object-lifetime.md)
- [11.3 Closures and References](11.3-closures-and-references.md)
