## pilang JS Formatter + Minifier

This project provides a JavaScript implementation of a formatter and minifier for the pilang programming language. It includes a scanner, parser, AST nodes, and formatting/minification utilities.

`PiCli.js` reads a `.pi` file and writes formatted or minified output back to that file. The native Pilang CLI uses the separate Pilang implementation.

## Features

- Parses pilang source into an AST
- Stable, readable formatting with comment preservation
- Minification shortens local identifiers and preserves imports
- CLI-style tester for quick local runs

## Requirements

- Node.js (ESM modules enabled)

## Quick Start

Format or minify a file in place from the repository root:

```bash
pilang fmt path\to\script.pi
pilang min path\to\script.pi
```

You can also call the utility wrapper directly:

```bash
node --experimental-default-type=module utils/JS/PiCli.js fmt path\to\script.pi
node --experimental-default-type=module utils/JS/PiCli.js min path\to\script.pi
```

The minifier preserves built-in and user-module imports. User modules must be
available when the minified source runs. Use `pilang pack` to create a standalone
package. The optional third argument from older programmatic callers is accepted
but no longer affects minification.

## Programmatic Usage

### Formatter

```js
import PiFormatter from "./PiFormatter.js";

const source = `let x=1+2;`;
const result = PiFormatter.format(source);

if (result.success) {
  console.log(result.code);
} else {
  console.error(result.error);
}
```

### Minifier

Minification is driven by AST nodes and a `PiContext` (which can mangle identifiers). Use the scanner + parser, then call `minify` on the statements.

```js
import PiScanner from "./PiScanner.js";
import PiParser from "./PiParser.js";
import PiContext from "./PiContext.js";

const source = `let counter = 1 + 2;`;
const scanner = new PiScanner(source);
const tokens = scanner.scanTokens();

const parser = new PiParser();
const statements = parser.parse(tokens);

const builtins = ["print", "println"]; // add pilang built-ins you want to preserve
const ctx = new PiContext(builtins, true); // true = enable mangling

const minified = statements.minify(ctx);
console.log(minified);
```

## Notes

- Formatting preserves leading/trailing comments and uses indentation rules implemented in the AST node classes.
- Local identifiers are mangled while named parameters and module-level names remain intact.
- The list of built-ins used in `PiTester.js` is a good starting point for real scripts.

## Files of Interest

- `PiFormatter.js` - formatting entry point
- `PiMangler.js` - name mangling for minification
- `PiContext.js` - scope handling for minification
- `PiCli.js` - CLI-style runner used by `pilang fmt` and `pilang min`
