# tensor Module

The `tensor` module provides multidimensional numeric arrays and operations.
Common creation, shape, elementwise, and reduction functions are available on
the root module. Specialized APIs live in `tensor.nn`, `tensor.math`,
`tensor.random`, `tensor.linalg`, `tensor.stats`, and `tensor.type`.

Because the module and its constructor share the name `tensor`, use
`import tensor:t` to bind the module object. A plain `import tensor` binds the
constructor function.

The [Tensor guide](../../8.%20Tensors/README.md) is the primary tutorial and
organizes the core APIs by task. This page is a module reference for the
specialized submodules.

```swift
import tensor.{tensor, zeros, mult}
import tensor.math.{matmult}
import tensor.nn.{sigmoid}

a = tensor([[1, 2], [3, 4]])
println(mult(a, 2))
println(matmult(a, a))
println(sigmoid(a))
```

## Creating tensors

`tensor.tensor(data)` converts rectangular numeric or boolean data to a tensor.
The `dtype` keyword accepts the integer constants `t.float32`, `t.float64`,
`t.int32`, `t.int64`, and `t.bool`; the default is `t.float64`.

```swift
import tensor:t

values = t.tensor(data=[[1, 2], [3, 4]], dtype=t.int32)
zeros = t.zeros(size=(2, 3), dtype=t.float32)
ones = t.ones(2, 3)
identity = t.eye(n=3)
filled = t.full(size=(2, 3), fill_value=7)
```

Creation functions also include `arange(start, end, step=1)` and
`linspace(start, end, steps=50)`. `arange` excludes the end value; `linspace`
includes both endpoints.

```swift
import tensor:t

println(t.arange(start=1, end=6, step=2)) // [1, 3, 5]
println(t.linspace(0, 1, 5))               // [0, 0.25, 0.5, 0.75, 1]
```

## Dtypes and conversion

Tensors have one dtype. The canonical dtype constants are `float16`,
`float32`, `float64`, `int8`, `uint8`, `int16`, `int32`, `int64`, and `bool`.
Aliases are `half`, `float`, `double`, `byte`, `short`, `int`, and `long`.

`dtype(value)` reports the canonical dtype name, while `to(value, dtype)`
returns a new tensor converted to the requested dtype. Both functions are
available from `tensor` and `tensor.type`; tensors also expose `dtype()` and
`to()` methods. Use `is_float`, `is_integer`, and `is_bool` to classify a
dtype. The methods `float16()`, `float()`, `double()`, `short()`, `int()`,
`long()`, and `bool()` are conversion shortcuts.

```swift
import tensor:t
import tensor.type.{dtype, to}

values = t.tensor([1.5, 2.25])
half_values = to(values, t.float16)
integers = values.long()

println(dtype(half_values)) // "float16"
println(integers.dtype())   // "int64"
println(half_values.is_float())
```

## Shape and indexing

`shape`, `ndim`, and `size` report a tensor's dimensions, rank, and element
count. `reshape`, `flatten`, `tran`, `permute`, `squeeze`, and
`expand_dims` return tensors with changed shapes. `slice`, `concat`, `stack`,
and `split` provide explicit slicing and combination operations. `concat` and
`slice` accept a `dim` keyword.

```swift
import tensor:t

a = t.tensor([[1, 2], [3, 4]])
println(t.shape(a))                   // (2, 2)
println(t.reshape(a, 4))              // [1, 2, 3, 4]
println(t.tran(a))                    // [[1, 3], [2, 4]]
println(t.squeeze(t.ones(1, 3, 1))) // [1, 1, 1]
```

Tensor indexing supports comma-separated indexes, slices, ellipsis, and
`nil`-inserted dimensions. Integer indexes and slices produce views; integer
array indexes and boolean masks produce copies.

```swift
import tensor:t

values = t.tensor([[1, 2, 3], [4, 5, 6]])
println(values[0, 1])   // 2
println(values[:, 1:3]) // [[2, 3], [5, 6]]
```

## Elementwise operations and reductions

Named elementwise helpers include `add`, `sub`, `mult`, `div`, `pow`, `neg`,
`exp`, `log`, `sqrt`, `abs`, `sign`, `clip`, `maximum`, `minimum`, `where`,
`map`, `eq`, `lt`, `le`, `gt`, and `ge`. Tensor arithmetic operators also
support broadcasting.

```swift
import tensor:t

values = t.tensor([1, 2, 3])
println(t.mult(values, 5))
println(t.map(values, x -> x * x))
println(values + 10)
```

Reductions include `sum`, `mean`, `min`, `max`, `prod`, `argmax`, `argmin`,
`any`, `all`, `reduce`, `variance`, `std`, `median`, and `cumsum`.
All tensor computations, including full reductions and scalar-valued product,
linear-algebra, statistics, and random-choice operations, return tensors. A
scalar result is represented by a rank-0 tensor; use `item()` to extract it.

## Specialized submodules

### `tensor.nn`

Provides `linear`, `conv2d`, `avgpool2d`, `maxpool2d`, `relu`, `sigmoid`, and
`softmax`.

```swift
import tensor.nn.{relu, softmax}
import tensor:t

activated = relu(t.tensor([-1, 2]))
probabilities = softmax(t.tensor([[0, 0], [1, 1]]), dim=1)
```

### `tensor.math`

Provides `matmult`, `dot`, `cross`, `outer`, and `trace`.

### `tensor.random`

Provides `seed`, `rand`, `randn`, `randint`, `shuffle`, `permutation`, and
`choice`.

### `tensor.linalg`

Provides `solve`, `inv`, `det`, `lu`, `qr`, `svd`, `eig`, `norm`, `rank`,
`pinv`, `cholesky`, and `lstsq`.

### `tensor.stats`

Provides `percentile`, `mode`, `cov`, `corrcoef`, and `zscore`.

Import a submodule operation directly using its dotted module path:

```swift
import tensor.linalg.{solve}
import tensor.stats.{corrcoef}
```

Tensor values can be iterated over by dimension. Iterating over a vector yields
rank-0 tensor values; iterating over a higher-rank tensor yields views of its
first-axis slices.
