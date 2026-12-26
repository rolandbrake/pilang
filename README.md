<p align="center">
  <a href="https://pi-lang.netlify.app/">
    <img src="resources/_pi_logo.png" alt="Pilang logo" width="500">
  </a>
</p>


<p align="center">
  A general-purpose scripting language for numerical and visual programming.
</p>

<p align="center">
  <a href="https://github.com/rolandbrake/pilang/releases"><img src="https://img.shields.io/github/v/release/rolandbrake/pilang?display_name=tag&include_prereleases" alt="Latest release"></a>
  <a href="https://github.com/rolandbrake/pilang/actions/workflows/release.yml"><img src="https://github.com/rolandbrake/pilang/actions/workflows/release.yml/badge.svg" alt="Release workflow"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="MIT License"></a>
</p>



<p align="center">
  <a href="https://pi-lang.netlify.app/">Website</a>
  |
  <a href="docs/README.md">Read the docs</a>
  |
  <a href="samples">Explore examples</a>
</p>

## Overview

Pilang is a scripting language written in C, with its own compiler, bytecode
virtual machine, and garbage collector. It offers functions, closures, classes,
modules, and rich collections, along with tensors, plotting, and graphics for
simulations, machine learning experiments, and games.

It runs natively on Windows and Linux, and in the browser through WebAssembly.

## Highlights

- **The language:** closures, classes, inheritance, operator hooks, iterators,
  and modules.
- **Numerics:** tensors, linear algebra, statistics, random sampling, and
  neural-network building blocks.
- **Visuals:** drawing, animation, image filters, 2D and 3D plots, and native
  3D graphics.
- **Interactivity:** keyboard and mouse input, audio, and music.
- **Tooling:** a REPL, bytecode builds, a test suite, and app packaging.

## Visual Computing

Turn data, functions, and simulations into 2D charts or interactive 3D plots;
process images with built-in filters; and explore scenes, meshes, and OBJ
models without leaving Pilang.

<p align="center">
  <a href="./samples/">
    <img src="resources/features.png" alt="Pilang charts, image processing, and 3D graphics" height="400">
  </a>
</p>


## Games

Pilang supports small interactive games with drawing, input, images, and audio.
Build them for the browser with WebAssembly or package them as standalone
Windows executables. Explore [ready-to-run games](https://github.com/rolandbrake/pilang-games).

<p align="center">
  <a href="https://github.com/rolandbrake/pilang-games" target="_blank">
    <img src="resources/_games.png" alt="Pilang games in progress" height="500">
  </a>
</p>


## Quick Taste

```swift
import math:m

area  = radius ->  m.PI * radius ** 2

radii = [2, 4, 8]

for r in radii 
    println("radius = " + r + ", area = " + area(r))

```

## Language Tour

### Expressive Collections

```swift
scores = [91, 72, 88, 91, 64, 72]

unique = {91, 72, 88, 64}
curved = [min(score + 5, 100) : score in scores]
honors = []

for score in curved
    if score >= 90
        honors += score

println("unique scores: " + unique)
println("honors: " + honors)
println("top three-ish: " + curved[0:3])
```

### Functions and Closures

```swift
fun make_counter(start = 0) {
    let value = start

    return () -> {
        value += 1
        return value
    }
}

next_id = make_counter(100)
println(next_id()) // 101
println(next_id()) // 102
```

### Classes, Inheritance, and Callable Objects

```swift
class Shape {
    area() {
        return 0
    }

    perimeter() {
        return 0
    }
}

class Rectangle: Shape {
    constructor(width, height) {
        this.width = width
        this.height = height
    }

    area() {
        return this.width * this.height
    }

    perimeter() {
        return 2 * (this.width + this.height)
    }

    format() {
        return "Rectangle(" +
               this.width + ", " +
               this.height + ")"
    }
}

class Circle: Shape {
    constructor(radius) {
        this.radius = radius
    }

    area() {
        return 3.14159 * this.radius * this.radius
    }

    perimeter() {
        return 2 * 3.14159 * this.radius
    }

    format() {
        return "Circle(" + this.radius + ")"
    }
}

shapes = [
    Rectangle(10, 5),
    Circle(3)
]

for shape in shapes {
    println(shape)
    println("area = " + shape.area())
    println("perimeter = " + shape.perimeter())
    println()
}
```

### Operator Hooks

Objects can participate in operators by defining compute methods, which makes domain objects feel native without changing the VM for every new type.

```swift
import lang

class Vec2 {
    constructor(x, y) {
        this.x = x
        this.y = y
    }

    compute(op, other) {
        if op == lang.OP_ADD
            return Vec2(this.x + other.x, this.y + other.y)
    }

    format() {
        return "Vec2(" + this.x + ", " + this.y + ")"
    }
}

println(Vec2(2, 3) + Vec2(4, 1))
```

### Plotting and Visualization

Pilang includes SDL-backed drawing and plotting modules for visual feedback.
The native `plot` module covers 2D charts, and `plot3d` supports surfaces,
meshes, wireframes, and scatter plots. Tensor data can be plotted directly.

```swift
import draw
import plot.{chart}
import tensor:t

ctx = draw.canvas(480, 480, "Plot Example")
cht = chart(ctx)


Xs = t.arange(0, 10)
Ys = t.tensor([0.8, 0.6, 0.4, 0.2, 0.1, 0.05, 0.01, 0.005, 0.001, 0.0001])

cht.line(Xs, Ys, draw.COLOR_BLUE)
   .title("Plot Example")
   .xlabel("X axis")
   .ylabel("Y axis")
   .grid(true)
   .show()
     
draw.run(ctx)
```

## Tensors

Numeric arrays are part of the language, so the usual operators work on them
directly, with broadcasting, indexing, and slicing. Use lists for general
collections and tensors for shaped numerical data.

```swift
import tensor:t

scores = t.tensor([[1, 4, 9], [16, 25, 36]])
offset = t.tensor([1, 2, 3])

println(scores + offset)            // broadcasting
println(t.mean(scores, dim=0))      // column means
println(scores[:, 1:3])             // slicing
println(scores @ t.tran(scores))    // matrix multiplication
```

Full reductions return a scalar tensor; use `t.item(...)` when you need a plain
number. See the [tensor guide](docs/8.%20Tensors/README.md) and the
[module reference](docs/9.%20Modules/9.4%20Built-in%20Modules/tensor.md).

## Install and run

Windows and Linux x64 builds are published on the
[Releases page](https://github.com/rolandbrake/pilang/releases).

### Windows x64

Download the ZIP, extract it, then open PowerShell in the extracted
`Pilang-v<version>` folder:

```powershell
.\bin\pilang.exe ver
.\bin\pilang.exe samples\fibonacci.pi
```

### Linux x64

Download and extract the `.tar.gz` archive, then run from its `Pilang-v<version>` folder:

```sh
./bin/pilang ver
./bin/pilang samples/fibonacci.pi
```

Each archive contains the runtime, `resources/`, examples, tests, benchmarks,
and Python test runners. The runtime is statically linked: no SDL DLLs or
Linux `.so` files are required or included. Pre-releases contain the newest
features and are still being tested.

### Build from source

Pilang includes source-build dependency kits for **Windows x64** and
**Linux x64**. A C23-capable GCC, GNU Make, and Python are required. Run
`make build` for the standard optimized build or `make debug` for a debug
build. `make release` also runs benchmarks for profile-guided optimization.

#### Windows

Use a 64-bit MinGW-w64 environment with GCC and GNU Make installed. Then run:

```sh
make build
./bin/pilang.exe samples/fibonacci.pi
```

The static headers and libraries are committed under
[`deps/windows-x64/`](deps/windows-x64/), so no dependency-download step is needed. The output is `bin/pilang.exe` and has no SDL
DLL dependency.

#### Linux

Install GCC, GNU Make, and `pkg-config`, then run:

```sh
make build
./bin/pilang samples/fibonacci.pi
```

The static kit is committed under [`deps/linux-x64/`](deps/linux-x64/), so the
output has no SDL or other shared-library dependency.

### macOS community support

macOS builds are not published yet. If you have a Mac and would like to help,
please test a source build or help create the static dependency kit. Open an
[issue](https://github.com/rolandbrake/pilang/issues) with your macOS version,
Apple Silicon or Intel architecture, and any build output.

### Package a Windows app

After building Pilang, add a `package.loon` beside your entry file and run:

```powershell
cd test\package
..\..\bin\pilang.exe pack
```

`pack` creates every target declared in `package.loon`. To create just one,
use `pilang pack target:win` or `pilang pack target:web`. A Windows `.exe`
includes the Pilang runtime and application, with no SDL DLLs required beside
it. See [`test/package/package.loon`](test/package/package.loon) for a
complete manifest example.

```loon
name: "My App"
version: "1.0.0"
entry: "main.pi"
targets:
  win:
    output: "my-app.exe"
  web:
    output: "dist"
```

### Build a `.px` project

Turn an entry script and its imported Pilang modules into a portable compiled
project file:

```sh
./bin/pilang build app.pi
./bin/pilang app.px
```

This creates `app.px` beside `app.pi`. A `.px` contains Pilang bytecode and is
run by the Pilang runtime; it is not a standalone Windows `.exe`. Normal source
execution uses a valid adjacent `.px` automatically and falls back to compiling
the source if the build is missing or stale. Run `pilang build` again to refresh
the file. See the
[PX project format](docs/13.%20Advanced%20Topics/13.6-px-file-format.md) for
details.

Show available commands:

```sh
./bin/pilang help
```

Developer helpers:

```sh
./bin/pilang dis test.pi
./bin/pilang fmt test.pi
./bin/pilang min test.pi
```

`fmt` and `min` rewrite the target file in place and require `PiForminator.px`
beside the Pilang executable. See [`utils/`](utils/) for the formatter and
minifier sources.

## Browser build

Build the WebAssembly version after installing Emscripten:

```sh
make web
```

This writes `pilang.html`, `pilang.js`, `pilang.wasm`, and associated assets to
`bin/`. Browser module availability differs from native builds: for example,
the native 2D `plot`, `draw3d`, OS, and socket modules are not available there.

Other useful targets:

- `make debug`: build a debug executable in `bin/`.
- `make test`: build and run the test suite.
- `make clean`: remove generated build outputs.

Run the end-to-end benchmark suite after a release build:

```powershell
python tools/run_benchmarks.py
```

See [`benchmark/README.md`](benchmark/README.md) for the included workloads and runner options.

## Project Layout

- `src/`: compiler, parser, VM, values, objects, modules, and runtime internals.
- `src/builtin/`: built-in native modules.
- `libs/`: Pilang libraries written in `.pi`.
- `ML/`: numerical and machine-learning experiments written in Pilang.
- `bin/`: local build outputs.
- `deps/windows-x64/`: checked-in Windows x64 static build dependencies.
- `deps/linux-x64/`: checked-in Linux x64 static build dependencies.
- `benchmark/`: end-to-end interpreter benchmark programs.
- `docs/`: language documentation and reference material.
- `test/`: examples and regression tests grouped by language area.

## Documentation

Start with the [documentation index](docs/README.md), then explore:

- [Language features](docs/1.%20Introduction/1.2-features.md)
- [Running Pilang](docs/1.%20Introduction/1.4-running-pilang.md)
- [Data types](docs/3.%20Data%20Types/README.md)
- [Functions](docs/6.%20Functions/README.md)
- [Objects and classes](docs/7.%20Objects%20and%20Classes/README.md)
- [Tensors](docs/8.%20Tensors/README.md)
- [Modules](docs/9.%20Modules/README.md)
- [Audio](docs/9.%20Modules/9.4%20Built-in%20Modules/audio.md)
- [2D plotting](docs/9.%20Modules/9.4%20Built-in%20Modules/plot.md)
- [3D plotting](docs/9.%20Modules/9.4%20Built-in%20Modules/plot3d.md)
- [Image processing](docs/9.%20Modules/9.4%20Built-in%20Modules/image.md)
- [Examples](docs/14.%20Examples/README.md)

## Testing

Run the test suite with:

```bash
python tools/run_tests.py
```

Tests cover core language behavior, tensors, modules, object/class behavior, runtime types, built-ins, and larger example programs.

## Website

The language website and playground are available at:

**https://pi-lang.netlify.app/**

Use it to read docs, browse examples, and try Pilang in the browser.

<p align="center">    
    <img src="resources/pi_monsters_gang.png" alt="The PI Monster!" width="400" />    
</p>


## License

This project is licensed under the terms in [LICENSE](LICENSE).