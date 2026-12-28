## Pilang Formatter + Minifier

This project provides a native Pilang formatter and minifier. It includes a scanner, parser, AST nodes, and formatting/minification utilities compiled into `bin/PiForminator.px`.

The native Pilang CLI runs the PX tool directly, so `fmt` and `min` do not require Node.js.

## Features

- Parses pilang source into an AST
- Stable, readable formatting with comment preservation
- Minification preserves identifiers, including named parameters and module exports
- CLI-style tester for quick local runs

## Requirements

- Pilang with `bin/PiForminator.px` present. Rebuild it with `pilang build utils\PiForminator.pi`, then copy `utils\PiForminator.px` to `bin\PiForminator.px`.

## Quick Start

Format or minify a file in place from the repository root:

```bash
pilang fmt path\to\script.pi
pilang min path\to\script.pi
```

You can run the compiled tool directly:

```powershell
pilang run bin\PiForminator.px fmt path\to\script.pi
pilang run bin\PiForminator.px min path\to\script.pi
```

## Programmatic Usage

### Formatter

```pi
import PiFormatter.{formatSource}

const result = formatSource("let x=1+2")
println(result.code)
```

### Minifier

The minifier removes whitespace while preserving identifiers, including named parameters and exports used by other modules.

```pi
import PiMinifier.{minifySource}

const result = minifySource("let counter = 1 + 2")
println(result.code)
```

## Notes

- Formatting preserves leading/trailing comments and uses indentation rules implemented in the AST node classes.
- Scope indentation uses one tab per level.
- Low-level callers can supply their own `PiContext` if they explicitly want identifier mangling; it may change named calls and module interfaces.

## Files of Interest

- `PiForminator.pi` - native CLI entry point
- `PiForminator.px` - compiled PX package copied to `bin/`
- `PiFormatter.pi` - formatting entry point
- `PiMinifier.pi` - minification entry point
- `PiContext.pi` - scope handling for minification
- `JS/` - JavaScript implementation
