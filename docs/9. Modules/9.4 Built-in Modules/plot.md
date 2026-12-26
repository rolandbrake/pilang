# plot Module

The `plot` module is Pilang's SDL-backed 2D plotting layer. It works with a
`draw` canvas and stores plot state in chart objects, so several charts can share
one window through subplots.

<!-- ![Pilang subplot example](subplot.png) -->

<p align="center">  
    <img src="subplot.png" alt="Pilang logo" width="400">  
</p>

```swift
import draw
import plot

let ctx = draw.canvas(720, 480, "2D Plot")
let chart = plot.chart(ctx)

chart.line([0, 1, 2, 3], [0, 1, 4, 9])
     .title("Quadratic")
     .xlabel("x")
     .ylabel("y")
     .grid(true)
     .show()
ctx.run()
```

The original `plot.method(chart, ...)` and `draw.method(ctx, ...)` forms are
still accepted. Chart series, labels, display options, layout, and `show()`
return the chart; methods with a meaningful result are chain terminators.
For shared plot background, grid, axis, text, and font settings, see
[`draw.canvas(..., style=...)`](draw.md).

## Tensor inputs and plot options

For numeric series, `line`, `scatter`, `step`, and `hist` accept 1D tensors
as well as lists. Lists can contain rank-0 tensor values. `line`, `scatter`,
and `step` require equally sized x and y data and report invalid numeric
values. `bar` accepts 1D tensor values with a list of labels. `func` also
accepts a 1D tensor of x values and a function returning a scalar tensor.
Numeric plotting arguments and numeric keyword options can be rank-0 tensors.

Image and matrix plots retain their tensor shapes: `heatmap` and `contour`
require 2D tensors; `imshow` accepts 2D or 3D tensors. Vector-field plots
accept four numeric coordinate/component lists or 1D tensors, or a pair of
2D component tensors.

The `cmap` keyword is supported by `imshow`, `heatmap`, and `contour`:
choose `viridis`, `plasma`, `inferno`, `magma`, `gray`, or `jet`. `imshow`
and `heatmap` also accept `colorbar`, `label`, `vmin`, and `vmax`.

Series keyword options are:

| Series | Keywords |
| --- | --- |
| `line`, `func`, `step`, `bar` | `color`, `width`, `alpha` |
| `scatter` | `color`, `marker`, `size`, `alpha` |
| `hist` | `bins`, `color`, `alpha` |
| `imshow`, `heatmap` | `cmap`, `colorbar`, `label`, `vmin`, `vmax` |
| `contour` | `levels`, `color`, `cmap`, `width` |
| `quiver`, `streamplot` | `color`, `width`, `alpha`, `scale` |

For the `marker` keyword, use `"o"`, `"s"`, or `"x"`.

```swift
import tensor:t

let xs = t.tensor([0, 1, 2])
plot.line(chart, xs, xs * xs, color=0x3366cc, width=2)
let grid = t.tensor([[0, 1], [2, 3]])
plot.heatmap(chart, grid, cmap="jet", colorbar=true)
```

## Chart Lifecycle

### `plot.chart(ctx)`

Creates a chart attached to a `draw` context.

```swift
let ctx = draw.canvas(640, 480, "Chart")
let chart = plot.chart(ctx)
```

### `plot.show(chart)`

Renders the chart. When the chart belongs to a canvas, call `draw.run(ctx)` after
`plot.show(chart)` to keep the window open and allow redraws.

```swift
plot.show(chart)
draw.run(ctx)
```

## Interactive controls

Show the charts with `plot.show` and call `draw.run(ctx)` to enable mouse and
keyboard interaction. These controls also work on
[3D plots](plot3d.md#interactive-controls); no additional script functions or
UI are required.

| Action | Control |
| --- | --- |
| Read coordinates | Hover over the plot; the cursor becomes a crosshair |
| Pan | Hold Ctrl and drag with the left mouse button |
| Zoom toward the pointer | Scroll the mouse wheel |
| Rotate a 3D plot | Drag with the left mouse button |
| Reset all plots on the canvas | Press Ctrl+O |

Each plot has a white coordinate ribbon with black text, regardless of the
canvas style. For 2D plots it shows the x and y position under the pointer;
for matrix and image plots, x and y refer to column and row positions. Dashes
are shown when the pointer is outside the plot area. Ctrl+O restores the
original pan and zoom, as well as the original rotation of 3D plots.

## Series

### `plot.line(chart, x, y_or_function, color = auto)`

Adds a line series. `x` and `y` can be lists of numbers or one-dimensional
tensors. Alternatively, pass a single-argument function as `y_or_function`; it
is evaluated for every x value. `color` is an optional integer RGB value, for
example `0xff0000`.

```swift
plot.line(chart, [0, 1, 2], [1, 3, 2], 0x3366cc)

let xs = math.arange(-5, 5, 0.25)
plot.line(chart, xs, x -> x * x)

import tensor:t
let tensor_xs = t.linspace(-5, 5, 20)
plot.line(chart, tensor_xs, tensor_xs * tensor_xs)
```

### `plot.scatter(chart, x, y, color = auto, shape = "circle")`

Adds a scatter series from lists or 1D tensors. The optional shape can be passed as the fourth argument
when no color is used, or as the fifth argument when a color is used.

```swift
plot.scatter(chart, [1, 2, 3], [2, 4, 3])
plot.scatter(chart, [1, 2, 3], [3, 1, 4], 0xdd3344, "square")
```

### `plot.bar(chart, labels, values, color = auto)`

Adds a bar chart. `labels` is normally a list of strings and `values` is a list
of numbers or a 1D tensor.

```swift
plot.bar(chart, ["A", "B", "C"], [12, 18, 9])
```

### `plot.hist(chart, values, bins = auto, color = auto)`

Adds a histogram from a list or 1D tensor of numeric values.

```swift
plot.hist(chart, samples, 20)
```

### `plot.step(chart, x, y, color = auto)`

Adds a step plot, useful for piecewise-constant data.

```swift
plot.step(chart, [0, 1, 2, 3], [4, 4, 2, 5])
```

### `plot.func(chart, x_values, fun, color = auto)`

Evaluates a Pilang function for every value in `x_values` and plots the result
as a line series. This is an alias for `plot.line(chart, x_values, fun, color)`;
prefer `plot.line` for new code.

```swift
plot.func(chart, [-2, -1, 0, 1, 2], x -> x * x)
```

## Matrix And Image Plots

### `plot.imshow(chart, image_or_tensor)`

Displays an `image` object or tensor data inside chart axes. A 2D tensor is
drawn as a heatmap with tick labels and a color scale. A 3D tensor must have
shape `[height, width, channels]` with `channels` in `1..4`.

```swift
import image

let img = image.load("resources/baboon.bmp")
plot.imshow(chart, img)
```

### `plot.heatmap(chart, tensor2d)`

Displays a 2D tensor as a heatmap.
The optional `cmap` is `viridis`, `plasma`, `inferno`, `magma`, `gray`, or `jet`.

```swift
import tensor:t

let z = t.tensor([[1, 2, 3], [4, 5, 6]])
plot.heatmap(chart, z)
```

### `plot.contour(chart, tensor2d, levels = auto, color = auto)`

Draws contour lines over a 2D tensor. `levels` controls how many value bands are
sampled.

<!-- ![Pilang contour plot](contour.png) -->

<p align="center">  
    <img src="contour.png" alt="Pilang logo" width="300">  
</p>

```swift
plot.contour(chart, z, 12, 0x222222)
```

## Vector Fields

### `plot.quiver(chart, x, y, u, v, color = auto)`

Draws arrows for a vector field. Use explicit coordinate lists:

```swift
plot.quiver(chart, xs, ys, us, vs, 0x444444)
```

or pass two 2D tensors for `u` and `v`:

```swift
plot.quiver(chart, u, v)
```

### `plot.streamplot(chart, x, y, u, v, color = auto)`

Uses the same accepted data layouts as `quiver`, but renders short connected
flow strokes instead of standalone arrows.

```swift
plot.streamplot(chart, xs, ys, us, vs)
```

## Labels And Display Options

### `plot.title(chart, text)`

Sets the chart title.

### `plot.xlabel(chart, text)`

Sets the x-axis label.

### `plot.ylabel(chart, text)`

Sets the y-axis label.

### `plot.grid(chart, enabled)`

Turns the grid on or off. `enabled` can be a boolean or a nonzero number.

### `plot.axes(chart, enabled)`

Turns axis lines on or off.

### `plot.tick(chart, enabled)`

Turns tick labels on or off.

### `plot.legend(chart, labels, x = auto, y = auto)`

Adds a legend. `labels` is a list of strings. Optional `x` and `y` place the
legend; omit them for automatic placement.

```swift
plot.legend(chart, ["train", "validation"])
plot.legend(chart, ["train", "validation"], 0.72, 0.12)
```

## Subplots

### `plot.subplot(chart, rows, cols, index)`

Places the chart in a subplot cell. `index` is 1-based and must be inside
`rows * cols`. Multiple chart objects can share the same canvas.

```swift
let ctx = draw.canvas(900, 500, "Subplots")

let left = plot.chart(ctx)
plot.subplot(left, 1, 2, 1)
plot.line(left, [0, 1, 2], [1, 4, 2])
plot.title(left, "Line")

let right = plot.chart(ctx)
plot.subplot(right, 1, 2, 2)
plot.bar(right, ["A", "B", "C"], [3, 6, 4])
plot.title(right, "Bars")

plot.show(left)
plot.show(right)
draw.run(ctx)
```

## Notes

- Chart functions mutate and return the chart, so calls can be grouped in any
  convenient order before `plot.show`.
- Colors are integer RGB values such as `0xff8800`.
- Tensor image plots expect `tensor` values from the `tensor` module.
