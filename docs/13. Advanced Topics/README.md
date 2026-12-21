# 13. Advanced Topics

This chapter explains how Pilang works below the surface. It is useful when you want to debug compiled code, write native built-ins, embed Pilang in another program, tune performance, or organize larger module trees.

Most programs do not need these details. You can write normal Pilang code using the syntax, functions, classes, and modules described in the earlier chapters. Advanced topics matter when you want to understand why the runtime behaves a certain way or when you are extending the language itself.

## Main runtime stages

A Pilang file moves through these stages:

1. Source text is scanned into tokens.
2. Tokens are parsed into language structures.
3. The compiler emits bytecode, constants, names, and debug metadata.
4. The VM executes bytecode using a stack, call frames, globals, modules, and managed heap objects.
5. The garbage collector reclaims unreachable heap objects.

## Sections

- [13.1 VM Architecture](13.1-vm-architecture.md)
- [13.2 Bytecode](13.2-bytecode.md)
- [13.3 Embedding Pilang](13.3-embedding-pilang.md)
- [13.4 Performance Tips](13.4-performance-tips.md)
- [13.5 Packaging System](13.5-packaging-system.md)
- [13.6 PX Project Build Format](13.6-px-file-format.md)
