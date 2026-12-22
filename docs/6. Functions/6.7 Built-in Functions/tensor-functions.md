# Tensor Functions

The `tensor` module exposes common tensor creation, shape, elementwise, and
reduction operations. Specialized functions are grouped into submodules.
For task-oriented documentation, start with the [Tensor guide](../../8.%20Tensors/README.md).

```swift
import tensor.{zeros, tensor, mult}
import tensor.nn.{sigmoid}
import tensor.math.{matmult}

let a = tensor([[1, 2], [3, 4]])
println(mult(a, a))
println(matmult(a, a))
println(sigmoid(a))
```

## Core operations

Creation functions include `zeros`, `ones`, `eye`, `full`, `arange`,
`linspace`, and `tensor`. Constructors accept `dtype` as one of `t.float32`,
`t.float64`, `t.int32`, `t.int64`, or `t.bool`; the default is `t.float64`.
Shape can be supplied positionally or with `size=`.

```swift
import tensor:t

let values = t.tensor(data=[[1, 2], [3, 4]], dtype=t.int32)
let zeros = t.zeros(size=(2, 3), dtype=t.float32)
let sequence = t.arange(start=0, end=10, step=2)
```

Shape helpers include `shape`, `ndim`, `size`, `reshape`, `flatten`,
`tran`, `permute`, `squeeze`, `expand_dims`, `slice`, `concat`, `stack`,
`split`, and the `is_tensor`, `is_scalar`, `is_vector`, and `is_matrix`
predicates.

Elementwise operations include `add`, `sub`, `mult`, `div`, `pow`, `neg`,
`exp`, `log`, `sqrt`, `abs`, `sign`, `clip`, `maximum`, `minimum`, `where`,
`map`, `eq`, `lt`, `le`, `gt`, and `ge`. Reductions include `sum`, `mean`,
`min`, `max`, `prod`, `argmin`, `argmax`, `any`, `all`, `reduce`, `variance`,
`std`, `median`, and `cumsum`.

Tensor arithmetic operators remain available for elementwise arithmetic and
broadcasting.

## Dtypes

`tensor.dtype(value)` returns a tensor's canonical dtype name. Convert a
tensor with `tensor.to(value, dtype)` or `value.to(dtype)`. Available dtypes
are `float16`, `float32`, `float64`, `int8`, `uint8`, `int16`, `int32`,
`int64`, and `bool`, with aliases `half`, `float`, `double`, `byte`, `short`,
`int`, and `long`. The `tensor.type` submodule exports `dtype`, `to`,
`is_float`, `is_integer`, and `is_bool`.

## Specialized modules

- `tensor.nn`: `linear`, `conv2d`, `avgpool2d`, `maxpool2d`, `relu`, `sigmoid`,
  and `softmax`
- `tensor.math`: `matmult`, `dot`, `cross`, `outer`, and `trace`
- `tensor.random`: `seed`, `rand`, `randn`, `randint`, `shuffle`,
  `permutation`, and `choice`
- `tensor.linalg`: `solve`, `inv`, `det`, `lu`, `qr`, `svd`, `eig`, `norm`,
  `rank`, `pinv`, `cholesky`, and `lstsq`
- `tensor.stats`: `percentile`, `mode`, `cov`, `corrcoef`, and `zscore`

Import a specialized operation directly, for example:

```swift
import tensor.nn.{sigmoid}
import tensor.linalg.{solve}
```
