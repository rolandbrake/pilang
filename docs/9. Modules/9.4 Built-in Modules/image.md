# image Package

The `image` package is Pilang's core image-processing API. It loads images into
native image objects, transforms image dimensions, displays and saves images,
and converts between images and tensors for numerical and machine-learning
workflows.

<div align="center">
    <img src="./grayscale.png" width=300 alt="Pilang image processing example"/>
</div>
<br/>

```swift
import image

let img = image.load("resources/baboon.bmp")
println(image.width(img), image.height(img), image.channels(img))

let small = image.resize(img, 256, 256)
image.save(small, "out.bmp")
```

## Package Modules

- [`image`](image.md): image loading, metadata, geometry, display, and tensor conversion
- [`image.filters`](image.filters.md): convolution, edge detection, thresholding, and filter kernels
- [`image.color`](image.color.md): grayscale, RGB/RGBA, and HSV conversions

Import child modules explicitly:

```swift
import image
import image.filters
import image.color
```

## Loading And Saving

### `image.load(path)`

Loads an image file and returns an image object. The loader uses SDL_image, so
common formats such as BMP, PNG, and JPG are supported when the native build has
those SDL_image backends.

```swift
let img = image.load("resources/lenna.png")
```

Relative paths are resolved from the directory containing the executing `.pi`
file. Absolute paths are used unchanged.

### `image.save(img, path)`

Saves an image to disk. The current implementation saves through SDL's BMP path,
so use a `.bmp` extension for predictable results.

```swift
image.save(img, "result.bmp")
```

## Metadata

### `image.width(img)`

Returns image width in pixels.

### `image.height(img)`

Returns image height in pixels.

### `image.channels(img)`

Returns the number of bytes per pixel in the current image surface.

```swift
println(image.width(img))
println(image.height(img))
println(image.channels(img))
```

## `image.overlaps(image_a, x_a, y_a, image_b, x_b, y_b, alpha = 1)`

Returns `true` when two images overlap at non-transparent pixels. Coordinates
refer to the top-left corner of each image. `alpha` is the minimum alpha value
that counts as solid, from `0` to `255`.

```swift
if image.overlaps(player, player_x, player_y, enemy, enemy_x, enemy_y) {
    println("hit")
}
```

Pass the optional alpha threshold by name with `alpha=`, for example
`image.overlaps(a, ax, ay, b, bx, by, alpha=128)`.

## Geometry

### `image.resize(img, width, height)`

Returns a resized copy of the image.

```swift
let resized = image.resize(img, 320, 240)
```

### `image.crop(img, x, y, width, height)`

Returns a cropped copy. The rectangle must be inside the image bounds.

```swift
let face = image.crop(img, 80, 60, 160, 160)
```

### `image.flip(img, axis)`

Returns a flipped copy. `axis` is `"x"` for horizontal flip or `"y"` for
vertical flip.

```swift
let mirror = image.flip(img, "x")
let upside_down = image.flip(img, "y")
```

## Display

### `image.show(img, title = "display image")`

Opens a simple SDL window and displays the image until the user closes the
window or presses a key.

```swift
image.show(img, "Preview")
```

The window title may be named: `image.show(img, title="Preview")`.

For chart-style display with axes, ticks, subplots, and heatmaps, use
`plot.imshow(chart, img)`.

## Tensor Conversion

### `image.img2tensor(img, normalize = false)`

Converts an image to a tensor with shape `[height, width, channels]`. If
`normalize` is true, channel values are scaled to `0..1`; otherwise they remain
in `0..255`.

```swift
import tensor:tn

let tensor_value = image.img2tensor(img, true)
println(tn.shape(tensor_value))
```

Use `image.img2tensor(img, normalize=true)` to name the conversion option.

### `image.tensor2img(tensor, normalize = false)`

Converts a tensor with shape `[height, width, channels]` back to an image.
`channels` must be from `1` to `4`. If `normalize` is true, values are treated
as `0..1` and scaled to `0..255`. If `normalize` is false and all values are
already in `0..1`, the converter auto-scales them to image range.

```swift
let t = image.img2tensor(img, true)
let copy = image.tensor2img(t, true)
```

Use `image.tensor2img(t, normalize=true)` to name the conversion option.

## Full Workflow

```swift
import image
import image.color
import image.filters

let img = image.load("resources/baboon.bmp")
let gray = image.color.rgb2gray(img)
let edges = image.filters.canny(gray, 40, 120)

image.save(edges, "edges.bmp")
```
