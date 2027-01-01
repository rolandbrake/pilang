# Collection Functions

Collection functions work with lists, tuples, sets, strings, maps, and other
iterable values.

## Stack-Like List Helpers

- `push(collection, value, ...)`: appends values to a list, or single-character strings to a string, and returns the new length
- `pop(collection)`: removes and returns the last item from a list or the last character from a string
- `peek(collection)`: returns the last item or character without removing it
- `empty(collection)`: returns whether the collection is empty

```swift
let items = [1, 2]

push(items, 3)
println(peek(items)) // 3
println(pop(items))  // 3
println(items)       // [1, 2]
```

## Inserting and Removing

- `insert(collection, index, value)`: inserts a value into a list or string and returns the collection
- `remove(collection, index_or_key)`: removes and returns a list item or string character; for maps, removes a key and returns the map
- `slice(start, end, step = 1)`: creates a slice descriptor for bracket slicing

```swift
let values = [10, 30]
insert(values, 1, 20)
println(values) // [10, 20, 30]

println(values[slice(0, 2)]) // [10, 20]
```

## Size and Search

- `len(value)`: returns the length or size of a value
- `contains(collection, value)`: returns whether `value` is present
- `index(collection, value)`: returns the index of `value`, or `-1` when it is not found
- `count(collection, value)`: counts matching values

```swift
let letters = ["a", "b", "a"]

println(len(letters))           // 3
println(contains(letters, "b")) // true
println(count(letters, "a"))    // 2
```

## Sorting

`sort(iterable, key=nil, reverse=false)` returns a new, stable sorted list.
Maps yield their keys. The optional key function receives
one element and is called once per element; `reverse=true` sorts in descending
order. Numbers, strings, and comparable lists and tuples can be sorted.
Iterator inputs are consumed. Numeric `NAN` values sort after other numbers
in ascending order.

```swift
let values = [3, 1, 2]
println(sort(values))        // [1, 2, 3]
println(values)              // [3, 1, 2]
println(sort(set("banana"))) // ["a", "b", "n"]
```

Use `col.sort(list)` or `list.sort()` to sort a list in place; both return
`nil`. These native functions do not accept a comparison function. The
separate `types.List` wrapper supports an optional comparator on its `sort`
and `sorted` methods.

```swift
import types
let wrapped = types.List([3, 1, 2])
let descending = wrapped.sorted((a, b) -> b - a)
// descending._items is [3, 2, 1]; wrapped is unchanged
wrapped.sort((a, b) -> b - a) // sorts wrapped in place and returns it
```

The wrapper comparator receives two items and returns a negative number when
the first belongs before the second, zero when they compare equal, and a
positive number when it belongs after. Omitting it uses the native ascending
order. The wrapper's `sorted` returns a new wrapper; its `sort` returns the
original wrapper for chaining. The wrapper comparator takes two arguments. The global `sort` instead accepts a one-argument key function.

## Combining and Repeating

- `concat(a, b)`: combines compatible collections
- `repeat(value, amount)`: repeats a string, list, or tuple
- `copy(value)`: returns a copied value
- `join(collection, separator = "")`: joins a list or tuple into a string

```swift
println(concat([1, 2], [3])) // [1, 2, 3]
println(repeat("ha", 3))    // hahaha
println(join(["pi", "lang"], "-")) // pi-lang
println(" ".join(sort(set("banana")))) // a b n
```

The string method `separator.join(iterable)` converts each element to a string
and places the separator between elements. An empty iterable produces `""`.

## Constructors

- `range(end)`, `range(start, end)`, `range(start, end, step)`: creates a range
- `list(value)`: converts an iterable value to a list
- `tuple()`, `tuple(value)`, `tuple(a, b, ...)`: creates a tuple or converts a list, tuple, or string to a tuple
- `set(value = nil)`: creates a set from an iterable value

```swift
println(list(1..4)) // [1, 2, 3]
let unique = set([1, 1, 2, 3])
println(unique)
```

## Iterable Utilities

These functions accept one or more iterable values, such as lists, tuples,
strings, ranges, sets, maps, and iterators. A map yields its keys. Iterators
are consumed as values are read, so reuse an iterator only if you intend to
continue from its current position. Collection inputs themselves are not
modified.

### `sum(iterable)`

Adds the iterable's numeric values and returns a number. An empty iterable
returns `0`. A non-iterable input or a nonnumeric element is a runtime error.

```swift
println(sum([4, 2, 3])) // 9
println(sum(1..4))       // 6
println(sum([]))         // 0
```

### `any(iterable)` and `all(iterable)`

`any` returns `true` if at least one element is truthy; `all` returns `true`
if every element is truthy. For an empty iterable, `any` returns `false` and
`all` returns `true`. Values follow Pilang's normal truth rules: for example,
`false`, `nil`, `0`, and an empty string are falsey.

Both functions stop reading as soon as the answer is known. With an iterator,
the remaining elements can still be read:

```swift
let values = iter([0, 2, 3])
println(any(values))  // true
println(next(values)) // 3
println(all([1, 2]))  // true
println(all([]))      // true
```

### `enumerate(iterable)`

Returns a new list of two-element lists, `[index, value]`. Indexes start at
zero and increase in iteration order. It eagerly reads the input and returns
`[]` for an empty iterable.

```swift
let pairs = enumerate("abc")
println(pairs)       // [[0, "a"], [1, "b"], [2, "c"]]
println(pairs[1][0]) // 1
println(pairs[1][1]) // b
```

For a direct loop over a collection, Pilang also supports `for index, value in
collection`. When looping over the list returned by `enumerate`, each element
is itself a pair; access it using `pair[0]` and `pair[1]`.

### `zip(first, second, ...)`

Accepts at least two iterables and eagerly returns a new list of rows. Each
row is a tuple containing one value from each input in argument order. Reading
stops when the first input is exhausted, so the result has the length of the
shortest input. Empty inputs produce `[]`. `nil` values are retained.

```swift
println(zip([1, 2, 3], "ab")) // [(1, "a"), (2, "b")]
println(zip([nil], [7]))      // [(nil, 7)]
```

Inputs are advanced from left to right. If a later iterator ends, earlier
iterators may already have advanced one extra item while forming the final,
discarded row. `col.zip` has the same behavior.

## Set Functions

- `union(a, b)`: returns values from either set
- `intersection(a, b)`: returns values shared by both sets
- `difference(a, b)`: returns values in `a` but not in `b`
- `symmetric_diff(a, b)`: returns values that appear in exactly one set
- `issubset(a, b)`: returns whether `a` is a subset of `b`
- `issuperset(a, b)`: returns whether `a` is a superset of `b`
- `isdisjoint(a, b)`: returns whether the sets share no values

```swift
let a = set([1, 2, 3])
let b = set([3, 4])

println(union(a, b))
println(intersection(a, b))
println(difference(a, b))
```

## `col` Module Helpers

The `col` module exports additional collection helpers:

- `col.sort(list)`: sorts a numeric or string list in place and returns `nil`
- `col.unshift(collection, value, ...)`: prepends values to a list or string and returns the new length
- `col.append(collection, value, ...)`: appends values to a list or string and returns the new length
- `col.reverse(collection)`: returns a reversed copy of a list or string
- `col.shuffle(list)`: shuffles a list in place and returns it
- `col.copy(collection)`: copies a list, string, or set
- `col.zip(a, b, ...)`: returns a list of tuples grouped from iterables
- `col.join(collection, separator = "")`: joins a list or tuple into a string
- `col.is_iterable(value)`: returns whether a value is iterable
- `col.add(set, value, ...)`: adds values or iterable contents to a set and returns it
- `col.clear(collection)`: clears a list, string, or set and returns it

```swift
import col

let values = [3, 1, 2]
col.sort(values)
println(values) // [1, 2, 3]

println(col.zip(["x", "y"], [1, 2])) // [("x", 1), ("y", 2)]
println(col.join(["x", "y"], ""))    // xy
```
