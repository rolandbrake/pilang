# math Module

The `math` module provides numeric constants and mathematical helpers.

```swift
import math
```

The elementwise functions `floor`, `ceil`, `sqrt`, `sin`, `cos`, `tan`,
`asin`, `acos`, `atan`, `deg`, `rad`, `exp`, `log2`, `log10`, and `logE`
accept a number, a list of numbers, or a tensor. They return a number, a new
list, or a new tensor respectively. Tensor results keep the input shape,
including for rank-0 tensors. `floor` and `ceil` preserve the tensor dtype;
the other functions preserve floating-point dtypes and convert integer or
boolean tensors to `float64`.

```swift
import tensor:t

let angles = t.tensor([[0, math.PI / 2], [math.PI, 0]])
let waves = math.sin(angles)  // tensor with shape (2, 2)
let roots = math.sqrt(t.tensor([1, 4, 9]))
```

For `asin` and `acos`, numbers and list elements outside `[-1, 1]` raise an
error. `log2` and `log10` similarly reject non-positive numbers and list
elements. Tensor inputs instead use floating-point domain behavior, which can
produce NaN or infinity. Check tensor inputs when those values are undesirable.

## Constants

- `math.PI`: pi
- `math.E`: Euler's number
- `math.TAU`: tau, equal to `2 * PI`
- `math.PHI`: the golden ratio
- `math.NaN`: not-a-number
- `math.INF`: positive infinity

```swift
println(math.PI)
println(math.TAU)
```

## `math.floor(value)`

Rounds a number down, or rounds each element of a list or tensor down.

```swift
println(math.floor(3.9))       // 3
println(math.floor([1.2, 2.8])) // [1, 2]
```

## `math.ceil(value)`

Rounds a number up, or rounds each element of a list or tensor up.

```swift
println(math.ceil(3.1))       // 4
println(math.ceil([1.2, 2.8])) // [2, 3]
```

## `math.sqrt(value)`

Returns the square root of a number, or each element of a list or tensor.

```swift
println(math.sqrt(25))      // 5
println(math.sqrt([4, 9]))  // [2, 3]
```

## `math.sin(value)`

Returns the sine of a value in radians, or each value in a list or tensor.

```swift
println(math.sin(math.PI / 2)) // 1
```

## `math.cos(value)`

Returns the cosine of a value in radians, or each value in a list or tensor.

```swift
println(math.cos(0)) // 1
```

## `math.tan(value)`

Returns the tangent of a value in radians, or each value in a list or tensor.

```swift
println(math.tan(math.PI / 4))
```

## `math.asin(value)`

Returns inverse sine in radians. Numbers and list elements must be between
`-1` and `1`; tensor elements follow the domain behavior described above.

```swift
println(math.asin(1)) // PI / 2
```

## `math.acos(value)`

Returns inverse cosine in radians. Numbers and list elements must be between
`-1` and `1`; tensor elements follow the domain behavior described above.

```swift
println(math.acos(1)) // 0
```

## `math.atan(value)`

Returns inverse tangent in radians.

```swift
println(math.atan(1))
```

## `math.deg(radians)`

Converts radians to degrees.

```swift
println(math.deg(math.PI)) // 180
```

## `math.rad(degrees)`

Converts degrees to radians.

```swift
println(math.rad(180)) // PI
```

## `math.sum(values)`

Returns the sum of a numeric list as a number. For a tensor, it follows
`tensor.sum`: the result is a tensor, `dim` optionally selects an axis, and
`keepdim=true` retains the reduced dimensions. A full reduction returns a
rank-0 tensor unless `keepdim` retains the dimensions; use `tensor.item` to
extract its value as a number.

```swift
println(math.sum([1, 2, 3, 4])) // 10
let matrix = t.tensor([[1, 2], [3, 4]])
println(t.item(math.sum(matrix))) // 10
println(math.sum(matrix, dim=0)) // tensor [4, 6]
println(math.sum(matrix, dim=1, keepdim=true)) // tensor [[3], [7]]
```

## `math.exp(value)`

Returns `E` raised to `value`, or maps a list or tensor.

```swift
println(math.exp(1)) // E
```

## `math.log2(value)`

Returns the base-2 logarithm. Numbers and list elements must be positive;
tensor elements follow the domain behavior described above.

```swift
println(math.log2(8)) // 3
```

## `math.log10(value)`

Returns the base-10 logarithm. Numbers and list elements must be positive;
tensor elements follow the domain behavior described above.

```swift
println(math.log10(1000)) // 3
```

## `math.logE(value)`

Returns the natural logarithm.

```swift
println(math.logE(math.E)) // 1
```

## `math.linspace(start, end, count)`

Returns `count` evenly spaced numbers from `start` to `end`, including both
endpoints.

```swift
println(math.linspace(0, 1, 5)) // [0, 0.25, 0.5, 0.75, 1]
```

## `math.arange(start, end, step = 1)`

Returns numbers from `start` up to but not including `end`.

```swift
println(math.arange(0, 5, 2)) // [0, 2, 4]
```
