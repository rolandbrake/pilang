# plot3d Module

The `plot3d` module provides Pilang's native 3D visualization layer. It renders
surfaces, meshes, wireframes, and 3D scatter data into a `draw` canvas using a
stable orthographic camera.


<div align ="center">
  <img src="surface.png" width = 400/>
</div>

<br/>
<br/>
<br/>


```swift
import draw
import plot3d
import tensor:t

let ctx = draw.canvas(700, 600, "3D Surface")
let chart = ctx.chart()
let z = t.tensor([[0, 1, 0], [1, 2, 1], [0, 1, 0]])

chart.surface(z)
     .title("Surface")
     .xlabel("x")
     .ylabel("y")
     .zlabel("z")
     .show()
ctx.run()
```

`ctx.chart()` creates a 3D chart when using the plot3d fluent API. The legacy
`plot3d.chart(ctx)` and `plot3d.method(chart, ...)` forms remain valid.
Series, labels, view options, subplots, and `show()` return the chart.
Charts on a canvas also share its [`style` map](draw.md), including background,
grid, axis, text, and font settings.

## Chart Lifecycle

### `plot3d.chart(ctx)`

Creates a 3D chart attached to a `draw` context.

### `plot3d.show(chart)`

Renders the 3D chart. When using a canvas window, call `draw.run(ctx)` after
showing the chart.

## Interactive controls

Show the charts with `plot3d.show` and call `draw.run(ctx)` to enable mouse
and keyboard interaction. These controls also work on [2D plots](plot.md#interactive-controls);
no additional script functions or UI are required.

| Action | Control |
| --- | --- |
| Read coordinates | Hover over the plot; the cursor becomes a crosshair |
| Pan | Hold Ctrl and drag with the left mouse button |
| Zoom toward the pointer | Scroll the mouse wheel |
| Rotate | Drag with the left mouse button |
| Reset all plots on the canvas | Press Ctrl+O |

A white ribbon with black text beneath each plot displays x, y, and z
coordinates independently of the canvas style. For surfaces, meshes, and
wireframes, it reports the interpolated point under the pointer, with x as
the tensor column and y as the row. For scatter plots, it reports a point
within 10 pixels of the pointer; if several points are in range, the frontmost
candidate is selected. Dashes appear when no point is found. Ctrl+O restores
the original pan, zoom, and rotation.

## Series

### `plot3d.surface(chart, z, ...)`

Adds a filled 3D surface from a 2D tensor. The tensor row and column indexes form
the x/y grid and each tensor value is used as z height.
The optional `cmap` is `viridis`, `plasma`, `inferno`, `magma`, `gray`, or `jet`.
`colorbar=true` displays the color scale; `label` supplies its label. `mesh`
accepts the same colormap options. Numeric keyword options accept rank-0 tensors.

The series keywords are:

| Series | Keywords |
| --- | --- |
| `surface` | `color`, `high_color`, `cmap`, `colorbar`, `label` |
| `mesh` | `color`, `high_color`, `cmap`, `colorbar`, `label`, `width` |
| `wireframe` | `color`, `width` |
| `scatter` | `color`, `size`, `alpha` |


<div align ="center">
  <img src="surface.png" width = 400/>
</div>

<br/>
<br/>
<br/>

```swift
plot3d.surface(chart, z)
plot3d.surface(chart, z, cmap="jet", colorbar=true)
```

### `plot3d.mesh(chart, z, ...)`

Adds a surface-like plot with mesh lines.

```swift
plot3d.mesh(chart, z)
```

### `plot3d.wireframe(chart, z, ...)`

Adds a wireframe plot from a 2D tensor.

<div align ="center">
  <img src="wireframe.png" width = 400/>
</div>

<br/>
<br/>
<br/>

```swift
plot3d.wireframe(chart, z)
```

### `plot3d.scatter(chart, x, y, z, ...)`

Adds 3D points from three numeric lists. The separate `x`, `y`, and `z`
arguments must be lists; to use tensor data, pass the point matrix described
below instead.


<div align ="center">
  <img src="scatter3d.png" width = 400/>
</div>

<br/>
<br/>
<br/>


```swift
plot3d.scatter(chart, xs, ys, zs)
```

You can also pass an `N x 3` tensor where each row is `[x, y, z]`.

```swift
plot3d.scatter(chart, points)
```

Numeric arguments after the data are kept as rendering options by the chart.

## Labels And View

### `plot3d.title(chart, text)`

Sets the chart title.

### `plot3d.xlabel(chart, text)`

Sets the x-axis label.

### `plot3d.ylabel(chart, text)`

Sets the y-axis label.

### `plot3d.zlabel(chart, text)`

Sets the z-axis label.

### `plot3d.grid(chart, enabled)`

Turns the 3D grid on or off. `enabled` can be a boolean or nonzero number.

### `plot3d.view(chart, azimuth, elevation, distance = current)`

Changes the camera angles. `azimuth` rotates around the vertical axis,
`elevation` tilts the view, and optional `distance` adjusts camera distance.

```swift
plot3d.view(chart, 45, 30)
plot3d.view(chart, 65, 22, 4)
```

## Subplots

### `plot3d.subplot(chart, rows, cols, index)`

Places a 3D chart in a subplot cell. `index` is 1-based.

```swift
let ctx = draw.canvas(900, 480, "3D Subplots")

let a = plot3d.chart(ctx)
plot3d.subplot(a, 1, 2, 1)
plot3d.surface(a, z)
plot3d.title(a, "Surface")

let b = plot3d.chart(ctx)
plot3d.subplot(b, 1, 2, 2)
plot3d.wireframe(b, z)
plot3d.title(b, "Wireframe")

plot3d.show(a)
plot3d.show(b)
draw.run(ctx)
```

## Notes

- Surface-style plots require 2D tensors.
- Scatter plots accept either `x`, `y`, `z` lists or an `N x 3` tensor.
- 3D charts share the same canvas model as `plot`, so 2D and 3D visualization
  can be mixed in one program by using separate chart objects.
