# 8. Tensors

Tensors are numeric multidimensional arrays: vectors, matrices, and
higher-rank data with a fixed shape and a single element type (`dtype`). The
built-in `tensor` module creates and manipulates them, and the language's
operators (`+`, `-`, `*`, `/`, `**`, `@`, `.*`, comparisons, indexing) work on
them directly.

Use tensors when your data is numeric and shaped like a vector, matrix, or
higher-dimensional array. Use lists when you need a general-purpose collection
that can mix value types.

## Importing

The module and its constructor share the name `tensor`, so a plain
`import tensor` binds the **constructor function**. Use an alias to bind the
**module object**, or import the names you need directly.

```swift
import tensor:t                          // t.zeros(...), t.tensor(...)
import tensor.{tensor, zeros, reshape}   // direct names
import tensor.linalg.{solve, det}        // submodule functions
```

## Modules

| Module            | Contents                                                        | Chapter |
|-------------------|-----------------------------------------------------------------|---------|
| `tensor`          | creation, shape, elementwise math, reductions, type checks      | 1ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“5     |
| `tensor.math`     | `matmult`, `dot`, `cross`, `outer`, `trace`                     | 6       |
| `tensor.linalg`   | `solve`, `inv`, `det`, `lu`, `qr`, `svd`, `eig`, `norm`, `rank`, `pinv`, `cholesky`, `lstsq` | 6 |
| `tensor.stats`    | `percentile`, `mode`, `cov`, `corrcoef`, `zscore`               | 7       |
| `tensor.random`   | `seed`, `rand`, `randn`, `randint`, `shuffle`, `permutation`, `choice` | 7 |
| `tensor.nn`       | `linear`, `dense`, `conv2d`, `avgpool2d`, `maxpool2d`, `relu`, `sigmoid`, `softmax`, `train_classifier_head` | 8 |

## Contents

1. [8.1 Creating tensors](8.1-creating-tensors.md): constructors, `dtype`, type rules
2. [8.2 Shape and views](8.2-shape-and-views.md): reshaping, views vs. copies, converting back to plain values
3. [8.3 Indexing and slicing](8.3-indexing-and-slicing.md): indexes, slices, masks, assignment, iteration
4. [8.4 Elementwise math](8.4-elementwise-math.md): operators, broadcasting, comparisons, `map`
5. [8.5 Reductions](8.5-reductions.md): `sum`, `mean`, `max`, `argmax`, `std`, `cumsum`, `reduce`

## Further reference

- [`tensor.math`, `tensor.linalg`, `tensor.stats`, `tensor.random`, and
  `tensor.nn`](../9.%20Modules/9.4%20Built-in%20Modules/tensor.md) cover the
  specialized APIs listed above.
- [Tensor functions](../6.%20Functions/6.7%20Built-in%20Functions/tensor-functions.md)
  is a compact function-family reference.

## A first example

```swift
import tensor:t
import tensor.stats.{zscore}

scores = t.tensor([[70, 80, 90], [60, 75, 95]])

println(t.shape(scores))              // (2, 3)
println(t.mean(scores, 0))            // column means
println(scores[:, 1:3])               // last two columns
println(zscore(scores, 1))            // standardize each row
println(scores @ t.tran(scores)) // matrix product
```

## Things to know up front

- **Views share data.** Integer indexes, slices, `reshape` of contiguous data,
  `tran`, `permute`, `squeeze`, and `expand_dims` return views. Writing
  through a view changes the source. Integer-array indexes and boolean masks
  return copies. See [Shape and views](8.2-shape-and-views.md).
- **Operators broadcast; named functions do not.** `a + row` broadcasts, but
  `t.add(a, row)` requires matching shapes (or a scalar).
- **Tensor computations return tensors.** Full reductions return rank-0
  tensors; use `item()` only when you need a plain value.
- **`variance`, `std`, and `zscore` use the sample estimator** (divide by
  `n - 1`) unless you pass `ddof=0`.
