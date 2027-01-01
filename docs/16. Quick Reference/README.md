# Pilang Quick Reference

These pages are a quick reference for the language and the APIs registered in
the current source tree. Start with the syntax page, then use the inventories
to locate a global function, receiver method, module export, or constant.

| Page | What it covers |
| --- | --- |
| [Language](16.1-language.md) | Syntax, values, operators, control flow, functions, objects, imports, and commands |
| [Global built-ins](16.2-globals.md) | Global constants and functions, with links to their reference |
| [Receiver methods](16.3-methods.md) | Native methods and aliases grouped by receiver type |
| [Module exports](16.4-modules.md) | Built-in modules, submodules, exported functions, and constants |
| [Tensor exports](16.5-tensor.md) | Tensor root module, submodules, functions, and dtype constants |
| [Source libraries](16.6-libraries.md) | Modules in `libs/` and the `types` wrapper classes |
| [Recipes](16.7-recipes.md) | Common complete examples using strings, collections, files, and tensors |

The API pages show function and method parameters, return behavior, aliases,
and named options where known. In signatures, `...` denotes additional values
or a variable-length shape, and `option=...` or `option=optional` identifies
an optional argument without specifying a literal default. These are notation,
not necessarily expressions to copy into a program. Receiver methods can take
different arguments from similarly named global functions.

Module availability depends on the build and platform. The pages summarize
the current implementation; follow the linked reference and source for further
constraints, errors, ownership, and platform limitations.

The [built-in function index](../15.%20Appendix/15.4-built-in-function-index.md),
[full grammar](../15.%20Appendix/15.1-full-grammar.md), and
[API audit](../15.%20Appendix/15.8-api-audit.md) provide additional detail.
