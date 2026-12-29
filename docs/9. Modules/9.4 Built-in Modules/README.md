# 9.4 Built-in Modules

Built-in modules are provided by the Pilang runtime. Import them with the same
syntax used for user modules.

```swift
import math
import tensor.{zeros, shape}
import sys.{EXIT_SUCCESS}
```

## Modules

- [col](col.md): collection helpers
- [audio](audio.md): audio clip loading, metadata, and playback
- [draw](draw.md): canvas drawing and events
- [draw3d](draw3d.md): native OpenGL indexed-mesh rendering
- [fs](fs.md): files, directories, and paths
- [func](func.md): higher-order function helpers
- [image](image.md): image loading, geometry, display, and tensor conversion
- [image.color](image.color.md): grayscale, RGB/RGBA, and HSV conversions
- [image.filters](image.filters.md): image filters, convolution kernels, and edge detection
- [io](io.md): input, output, prompts, and formatting
- [lang](lang.md): language and operator constants
- [net.socket](net.socket.md): synchronous TCP client sockets
- [math](math.md): math constants and numeric helpers
- [os](os.md): operating-system helpers
- [plot](plot.md): 2D charts, image display, heatmaps, vector fields, and subplots
- [plot3d](plot3d.md): 3D surfaces, meshes, wireframes, scatter plots, and camera views
- [random](random.md): random numbers, choices, and shuffling
- [runtime](runtime.md): runtime metadata, modules, garbage collection, memory, and VM inspection
- [stats](stats.md): statistics helpers
- [string](string.md): string utilities
- [sys](sys.md): process and runtime information
- [tensor](tensor.md): tensors and numerical arrays
- [time](time.md): clocks, dates, timers, and intervals
- [type](type.md): type checks and conversions

Built-in module exports are public unless documented otherwise.
