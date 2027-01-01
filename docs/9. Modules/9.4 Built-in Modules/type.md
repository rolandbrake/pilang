# type Module

The `type` module provides type inspection and conversion helpers that do not
duplicate global built-ins such as `type()`, `str()`, and `list()`.

```swift
import type:tp
```

## `type.instanceof(value, type_name)`

Returns whether `value` has the given runtime type name.

```swift
println(tp.instanceof(10, "number"))    // true
println(tp.instanceof("pi", "string"))  // true
println(tp.instanceof(1..5, "range"))   // true
```

Use global `type(value)` when you need the runtime type name itself.

## `type.size(value)`

Returns a size-like value for the input. For strings, lists, and maps, it
reports their lengths; for tensors, it reports the total element count. For
ranges, the current implementation calculates `(end - start) / step + 1`,
which is not necessarily the number of values iterated. For primitives, it
reports the runtime value slot size.

```swift
println(tp.size("abc"))     // 3
println(tp.size([1, 2, 3])) // 3
```

## `type.nil(value)`

Returns whether a value is `nil`.

```swift
println(tp.nil(nil)) // true
```

## `type.int(value)`

Converts a number or a decimal integer string to an integer-valued number.
Fractions are truncated toward zero. Global `int(value)` uses the same
implementation and conversion rules. Strings may have leading whitespace and
an optional sign, followed by decimal digits; trailing characters, empty
strings, non-finite numbers, and out-of-range strings cause an error. Pilang
numbers use floating-point representation, so large integers can be rounded.

```swift
println(tp.int(3.9))    // 3
println(tp.int("42"))   // 42
```

## `type.float(value)`

Converts a number or numeric string to a floating-point number.

```swift
println(tp.float("3.14")) // 3.14
```

Use global `str(value)` to convert a value to its string representation.

## `type.bool(value)`

Converts a value using Pilang truthiness.

```swift
println(tp.bool(0))      // false
println(tp.bool([1, 2])) // true
```

Use global `list(value)` to convert an iterable value to a list. Lists are
shallow-copied.

## `type.bytes(value)`

Converts a string to a list of byte values, or validates and returns a byte list
from integers between `0` and `255`.

```swift
println(tp.bytes("ABC")) // [65, 66, 67]
println(tp.bytes([65, 66, 67]))
```
