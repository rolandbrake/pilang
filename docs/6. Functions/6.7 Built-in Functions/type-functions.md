# Type Functions

Type functions inspect and convert values at runtime.

## Inspection

- `type(value)`: returns the value's type name
- `is_num(value)`: true for numbers
- `is_str(value)`: true for strings
- `is_bool(value)`: true for booleans
- `is_list(value)`: true for lists
- `is_map(value)`: true for maps

```swift
println(type(10))       // number
println(is_num(10))     // true
println(is_str("pi"))   // true
println(is_list([1]))   // true
```

## Conversion

- `num(value)`: converts a compatible value to a number
- `int(value)`: converts a number or decimal integer string to an integer-valued number, using the same conversion as `type.int`
- `str(value)`: converts a value to a string
- `bool(value)`: converts a value to a boolean using Pilang truthiness
- `list(value)`: converts an iterable value to a list

```swift
println(num("42"))    // 42
println(int("42"))    // 42
println(int(-3.9))    // -3
println(str(42))      // "42"
println(bool(""))     // false
println(bool([1, 2])) // true
println(list(1..4))   // [1, 2, 3]
```

`int` truncates numeric fractions toward zero. Its string input permits leading
whitespace and an optional sign, followed by decimal digits. Empty strings,
trailing characters, non-finite numbers, and out-of-range strings are errors.
The result is a Pilang number, so floating-point precision applies to large
integers.

## Truthiness

`bool` follows the same truthiness rules used by `if`, `while`, `&&`, `||`,
and `!`.

Falsey values include:

- `false`
- `nil`
- `0`
- `""`
- `[]`
- empty maps
- empty modules
- zero-size tensors
- ranges whose start and end are the same

All other values are truthy.

More detailed type utilities are exported by the `type` module.
