# Interpreter-Z User Guide

Interpreter-Z (`iz`) is a small BASIC-like scripting language for describing
calculations and drawing on a one-bit monochrome canvas. Numerical expressions
are evaluated by Plotter-Z's evaluator-z engine, while iz handles control flow,
variables, arrays, subroutines and drawing commands.

This guide is aimed at script authors. It covers the language syntax, runtime
semantics, plotting behavior, error messages and the `iz-test` utility used to
run and inspect scripts.

## Table of Contents

1. [Overview](#1-overview)
2. [Quick Start](#2-quick-start)
3. [Source Syntax](#3-source-syntax)
4. [Expressions and Functions](#4-expressions-and-functions)
5. [Variables](#5-variables)
6. [Arrays](#6-arrays)
7. [Control Flow](#7-control-flow)
8. [Subroutines and Recursion](#8-subroutines-and-recursion)
9. [Canvas and Drawing](#9-canvas-and-drawing)
10. [Errors and Debugging](#10-errors-and-debugging)
11. [Complete Examples](#11-complete-examples)
12. [Quick Reference](#12-quick-reference)

---

## 1. Overview

An iz program is a plain text file with **one statement per line**. Statements
are executed from top to bottom, with control flow provided by familiar
BASIC-like blocks:

- `if` / `elseif` / `else` / `endif`
- `while` / `endwhile`
- `for` / `next`
- `sub` / `endsub` and `gosub`

The language has:

- Scalar numeric variables, either global or local to a subroutine
- Global one-dimensional arrays
- Subroutines with parameters and recursion
- Numerical expressions, including the mathematical functions from evaluator-z
- Drawing commands on a monochrome canvas: `point`, `line` and `clr`

There is no string type, no input/output statement and no boolean type.
Comparison and logical expressions produce numeric `0` (false) or `1` (true);
any non-zero numeric value is treated as true by `if`, `while` and `for`.

### Minimal program

```basic
# Draw a diagonal line on an 8x8 canvas
line 0, 0, 7, 7, 1
```

Run it from the project root with:

```sh
iz-test -r --canvas -s 8x8 script.iz
```

---

## 2. Quick Start

### Building the test utility

From the project root:

```sh
make iz-test
```

On systems where `make` is provided as `mingw32-make`, use that command
instead.

### Running a script

`iz-test` accepts a source file path, or `-` to read the program from standard
input:

```sh
iz-test -r script.iz
iz-test -r - < script.iz
```

The basic options are:

| Option | Meaning |
|---|---|
| `-r` | Run the program after compiling it |
| `-l` | Print the compiled IZ and EZ instructions |
| `--header` | Print the binary header fields |
| `-s WxH` | Set the canvas size, for example `-s 16x8` |
| `--canvas` | Print the canvas as ASCII after running |
| `--var name` | Print the value of a global scalar after running; may be repeated |
| `--globals` | Print all global scalar values after running |
| `--array name` | Print a global array after running; may be repeated |
| `--max-steps N` | Stop with an error after at most `N` executed instructions |
| `--max-depth N` | Set the subroutine call-stack depth limit |
| `-o file` | Write a compiled `.izb` binary file |
| `-i file` | Load and run a compiled `.izb` binary file |
| `-e source` | Compile a one-line source string |
| `-h`, `--help` | Print usage information |

The default test canvas is `16x16`, the default maximum call depth is `256`,
and the default execution step limit is `1000000`. Without `-r` (or an option
that implies running, such as `--canvas` or `--var`), `iz-test` only compiles
the program.

### First program

```basic
# Sum the numbers from 1 to 10
dim total = 0
dim i = 0
for i = 1 to 10
  total = total + i
next i
```

```sh
iz-test -r --var total script.iz
```

Output:

```text
HALT end
VAR total = 55
```

The `HALT end` line means the program reached its end normally. If the program
executes a `stop` statement, the output is `HALT stop`.

---

## 3. Source Syntax

### Lines and comments

- Each source line contains at most one statement.
- Blank lines are ignored.
- `#` starts a comment that continues to the end of the line.
- Leading and trailing whitespace is ignored.
- Indentation is only for readability; it does not affect execution.

```basic
# This is a comment
dim x = 10   # trailing comments are allowed
```

A line whose first token is not a keyword is treated as an assignment
statement, such as `x = x + 1`.

### Identifiers

Identifiers consist of letters, digits and underscores, and do not begin with
a digit. Keywords are lowercase and case-sensitive: `if` is a keyword while
`IF` is not.

Keywords used at the start of a statement include:

```text
if  elseif  else  endif
while  endwhile
for  next
sub  endsub  gosub
dim  array  set  get
break  return  stop
point  line  clr
```

Do not use keywords or evaluator-z function names as variable names.

### Statement forms

Every statement must be on its own line. In particular, two statements cannot
share a line separated by a colon or semicolon.

### Names are unique across the whole program

All scalar variables (global, local and parameters), arrays and subroutines
share one namespace. Using the same name twice anywhere in a program is a
compile error. For example, two different subroutines cannot both declare a
local variable named `i`, and a global variable cannot share a name with a
local variable or an array.

```basic
# Compile error: duplicate name 'i'
dim i = 0
sub count()
  dim i = 1
endsub
```

Choose distinct names for each variable, parameter, array and subroutine.

---

## 4. Expressions and Functions

Expressions use the syntax of formula-z and are evaluated by evaluator-z.
Expressions may contain:

- Decimal number literals, such as `42`, `3.14` or `0.5` (scientific notation is not supported)
- Scalar variables that have been declared earlier in the source
- Parenthesized subexpressions
- Unary `-` and `!`
- Binary arithmetic, comparison and logical operators
- Built-in mathematical functions

Expression evaluation always produces a single-precision floating-point number.

### Operators

Listed from highest to lowest precedence:

| Operators | Meaning |
|---|---|
| `^` | Power |
| unary `-` | Negation |
| `!` | Logical NOT: `0` becomes `1`, non-zero becomes `0` |
| `*`, `/`, `%` | Multiply, divide, modulo |
| `\` | Integer division (operands converted to integers) |
| `+`, `-` | Add, subtract |
| `>`, `<`, `>=`, `<=` | Relational comparisons |
| `=`, `<>` | Equal, not equal |
| `&&` | Logical AND |
| `||` | Logical OR |

Notes:

- In an expression, `=` means comparison, not assignment. Assignment uses a
  statement of the form `variable = expression`.
- Comparisons and logical operations produce `1` for true and `0` for false.
- Division or modulo by zero produces a runtime error.
- `^` with an invalid domain, or `sqr`/`log`/`ln` with an out-of-domain input,
  produces a runtime domain error.

Examples:

```basic
dim a = (1 + 2) * 3
dim b = 2 ^ 3
dim c = 7 \ 2
dim d = 7 % 2
dim e = a > b && b <> c
```

### Built-in functions

Functions are called as `name(arg1, arg2, ...)`.

| Function | Description | Arguments |
|---|---|---|
| `sin(x)` | Sine | 1 |
| `cos(x)` | Cosine | 1 |
| `tan(x)` | Tangent | 1 |
| `asin(x)` | Arcsine | 1 |
| `acos(x)` | Arccosine | 1 |
| `atan(x)` | Arctangent | 1 |
| `sqr(x)` | Square root | 1 |
| `exp(x)` | Exponential `e^x` | 1 |
| `abs(x)` | Absolute value | 1 |
| `log(x)` | Common logarithm (base 10) | 1 |
| `log(m, n)` | Logarithm of `n` to base `m` | 2 |
| `ln(x)` | Natural logarithm | 1 |
| `sinh(x)` | Hyperbolic sine | 1 |
| `cosh(x)` | Hyperbolic cosine | 1 |
| `tanh(x)` | Hyperbolic tangent | 1 |
| `asinh(x)` | Inverse hyperbolic sine | 1 |
| `acosh(x)` | Inverse hyperbolic cosine | 1 |
| `atanh(x)` | Inverse hyperbolic tangent | 1 |
| `int(v, low, high, expr)` | Definite integral of `expr` with respect to `v` | 4 |
| `dif(v, at, expr)` | Numerical derivative of `expr` with respect to `v` at `at` | 3 |
| `sum(v, low, high, expr)` | Summation of `expr` for integer `v` from `low` to `high` | 4 |
| `prd(v, low, high, expr)` | Product of `expr` for integer `v` from `low` to `high` | 4 |

The loop variable used by `int`, `dif`, `sum` or `prd` must already be a
declared scalar variable:

```basic
dim k = 0
dim total = sum(k, 1, 4, k * k)
dim derivative = dif(k, 2, k * k)
dim area = int(k, 0, 1, k * k)
```

`sum` and `prd` include both integer bounds, round non-integer bounds inward,
and return `0` or `1` respectively when the range is empty. Numerical
integration and series evaluation may fail with `INTEGRATION_TIMEOUT` or
`SERIES_TIMEOUT` for difficult expressions.

### Function call errors

Using an unknown function or the wrong number of arguments is a compile-time
semantic error:

```basic
dim a = foo(1)       # FUNCTION_UNDEFINED
dim b = sin(1, 2)    # FUNCTION_PARAM_MISMATCH
```

### Arrays are not expressions

Array elements cannot be used directly inside expressions. They must be read
with `get` or written with `set`:

```basic
array values(4)
set values(0) = 10
dim x = 0
get x = values(0)
dim y = x + 1
```

Writing `dim x = values(0)` is a compile-time error.

---

## 5. Variables

### Global and local scalars

Scalar variables are created with `dim`:

```basic
dim a = 1, b, c = 2
```

The statement may declare several variables separated by commas. A declaration
without `= expression` gives the variable an initial value of `0`.

Scope is determined by where the declaration appears:

- At top level, outside any `sub`: the variable is **global**.
- Inside a `sub`: the variable is **local** to that subroutine.

```basic
dim globalValue = 10        # global

sub example(arg)             # arg is a local parameter
  dim localValue = arg + 1   # local variable
  globalValue = globalValue + localValue
endsub
```

Local variables can only be read and written inside the subroutine that
declared them. Global variables are visible everywhere, including inside
subroutines.

### Initial values

- All global variables are set to `0` when the program starts.
- All local variables and parameters of a subroutine are set to `0` when a
  call to that subroutine begins, and the caller's local values are restored
  when the call returns.
- A `dim` statement assigns its initializer (or `0` if it has no initializer)
  only when execution actually reaches that statement.

```basic
dim a                       # a is initially 0
if 0
  dim b = 7                 # declared, but never executed
endif
```

Here both `a` and `b` remain `0`, because the `dim b` statement was skipped.

A `dim` statement may appear anywhere, including inside `if`, `while`, `for`
or a subroutine. Re-executing a `dim` statement assigns its initializer again:

```basic
dim i = 0
for i = 1 to 3
  dim t = i * 2             # t is reset each iteration
next i
```

After the loop, `t` is `6`.

You are responsible for ensuring that a declaration has been executed before
you rely on its initialized value. The compiler checks that a variable is
declared earlier in the source than a use of it, but it does not require the
declaration to be outside a conditional branch.

### Assignment

Use a plain assignment statement to change a scalar:

```basic
count = count + 1
name = expression
```

The target must be a declared scalar variable visible at that point. Arrays
must be written with `set`, not ordinary assignment.

### Parameters are passed by value

Assigning to a parameter only changes the local parameter, not the caller's
variable:

```basic
dim x = 5
sub change(v)
  v = 99
endsub
gosub change(x)              # x is still 5
```

---

## 6. Arrays

Iz supports global one-dimensional arrays of numbers. Arrays are declared with
`array` and are written and read with `set` and `get`:

```basic
array arr(sizeExpression)
set arr(indexExpression) = valueExpression
get destinationVariable = arr(indexExpression)
```

Example:

```basic
array squares(5)             # indices 0..4
dim i = 0
for i = 0 to 4
  set squares(i) = i * i
next i

dim value = 0
get value = squares(3)       # value becomes 9
```

Rules:

- Arrays are **global**, even if an `array` statement appears inside a
  subroutine. All subroutines can read and write a declared array.
- `array` allocates storage and fills all elements with `0` when execution
  reaches the statement.
- The size expression is evaluated by evaluator-z and converted to an integer
  by truncation toward zero. A size less than or equal to zero produces the
  runtime error `ARRAY_SIZE_ERROR`.
- Indices are **zero-based**. The index expression is converted to an integer
  by truncation toward zero.
- An index outside `0 <= index < length` produces `ARRAY_INDEX_ERROR`.
- Using `set` or `get` before the `array` statement has actually executed
  produces `ARRAY_NOT_INITIALIZED`.
- An array can only be allocated once. Executing the same `array` statement a
  second time (for example, inside a loop or on a repeated subroutine call)
  produces `ARRAY_ALREADY_DEFINED`.
- Array names must be unique and cannot share a name with a scalar variable or
  subroutine.
- Array elements cannot appear directly in expressions; use `get` first.

---

## 7. Control Flow

### `if` / `elseif` / `else` / `endif`

```basic
if condition
  statements
elseif otherCondition
  statements
else
  statements
endif
```

- A condition is true when its numeric value is non-zero.
- Conditions are evaluated by evaluator-z.
- `elseif` may be repeated; `else` is optional and may appear at most once,
  after all `elseif` branches.
- Blocks can be nested.

Example:

```basic
dim x = 2
dim result = 0

if x = 1
  result = 10
elseif x = 2
  result = 20
else
  result = 30
endif
```

`result` becomes `20`.

### `while` / `endwhile`

```basic
while condition
  statements
endwhile
```

The condition is tested before each iteration. If it is false initially, the
body is skipped.

```basic
dim i = 0
dim total = 0
while i < 10
  i = i + 1
  total = total + i
endwhile
```

### `for` / `next`

```basic
for variable = beginExpression to endExpression [step stepExpression]
  statements
next variable
```

- The loop variable must be a previously declared scalar variable.
- `beginExpression`, `endExpression` and `stepExpression` are evaluated once
  when the `for` statement is reached.
- If `step` is omitted, the step is `1`.
- The step may be negative.
- The loop continues while:
  - `variable <= endExpression` for a positive step
  - `variable >= endExpression` for a negative step
- The `next` statement must name the same variable as the matching `for`.
- `step` equal to zero is not checked by the interpreter and can create an
  infinite loop. You are responsible for avoiding this.

After a completed loop, the variable holds the value produced by the final
step that failed the boundary test. For example, after `for i = 1 to 5`, `i`
is `6`; after `for i = 5 to 1 step -2`, `i` is `-1`; if the range is empty
from the start, the variable keeps the initial `beginExpression` value.

```basic
dim i = 0
dim total = 0
for i = 1 to 5
  total = total + i
next i
```

### `break`

`break` ends the innermost enclosing `for` or `while` loop. It must be placed
inside a loop and on a line by itself.

```basic
dim i = 0
dim total = 0
while i < 10
  i = i + 1
  if i = 5
    break
  endif
  total = total + i
endwhile
```

Here the loop stops when `i` becomes `5`, and `total` is `10` (the sum of
`1` through `4`).

In nested loops, `break` affects only the innermost loop. In a `for` loop it
also correctly removes the loop's saved range state, so an enclosing loop can
continue normally.

### `return`

`return` ends the current subroutine immediately. It is valid only inside a
`sub` and must be alone on its line.

```basic
sub showPositive(x)
  if x <= 0
    return
  endif
  lastValue = x
endsub
```

If `return` is executed inside a loop, any loop state belonging to the
current subroutine call is discarded before control returns to the caller.
The caller's own loop state is preserved.

### `stop`

`stop` ends the entire program immediately, from anywhere: top level, inside a
loop, or inside a subroutine.

```basic
dim i = 0
for i = 1 to 10
  if i = 3
    stop
  endif
next i
```

`iz-test` prints `HALT stop` for a program stopped this way. Programs that
finish all statements normally print `HALT end`.

---

## 8. Subroutines and Recursion

### Defining a subroutine

```basic
sub name(parameter1, parameter2)
  statements
endsub
```

Subroutines must be defined at top level (not inside another subroutine or
inside a control-flow block). They may appear before or after the main
statements; the top-level execution flow automatically skips over subroutine
bodies. A subroutine with no parameters may be written as `sub name()` or
simply `sub name`.

### Calling a subroutine

```basic
gosub name(argument1, argument2)
gosub noArgumentSub()
gosub noArgumentSub
```

- The number of arguments must match the subroutine's parameter count.
- Arguments are evaluated and passed by value.
- A `gosub` may call a subroutine defined later in the file.
- Subroutines have no return value; communicate results through global
  variables or global arrays.
- A subroutine may modify global variables.
- Local variables and parameters are private to the current call. On entry
  they start at `0` and receive arguments; on return the caller's local
  variables are restored. This makes recursion safe.

### Recursion

Subroutines may call themselves directly or indirectly:

```basic
dim result = 1

sub fact(k)
  if k <= 1
    result = 1
    return
  endif
  gosub fact(k - 1)
  result = result * k
endsub

gosub fact(5)
```

After this program runs, `result` is `120`.

Recursive calls preserve each call's local variables. The test utility has a
default call-stack limit of `256` calls; exceeding it produces the runtime
error `CALL_STACK_OVERFLOW`. The limit can be adjusted with `--max-depth N`
when using `iz-test`.

---

## 9. Canvas and Drawing

Every interpreter instance owns a monochrome (one-bit) canvas. Its width and
height are supplied when the interpreter starts. With `iz-test`, set the size
with:

```sh
iz-test -r --canvas -s 32x24 script.iz
```

Coordinates use a top-left origin:

- `x = 0` is the leftmost pixel column, increasing to the right.
- `y = 0` is the top row, increasing downward.
- Valid pixels are `0 <= x < width` and `0 <= y < height`.

### Coordinate and color conversion

- Coordinate expressions are evaluated by evaluator-z and converted to
  integers using `floor`.
- Pixels outside the canvas are clipped/ignored; drawing does not abort.
- Color expressions are converted to an integer by truncation toward zero:
  - `0` clears the pixel/segment.
  - Any non-zero value sets the pixel/segment.

### `point x, y, color`

Draws or clears one pixel.

```basic
point 3, 2, 1              # set pixel (3, 2)
point 3.9, 2.1, 1          # floor => (3, 2)
point 0, 0, 2              # non-zero => set pixel (0, 0)
point 1, 1, 0              # clear pixel (1, 1)
```

### `line x1, y1, x2, y2, color`

Draws a clipped straight line using Bresenham's algorithm. Both endpoints are
converted using `floor`, the line is clipped to the canvas rectangle, and then
pixels are drawn or cleared according to `color`.

```basic
line 0, 0, 7, 7, 1         # diagonal line
line 0, 7, 7, 0, 1         # opposite diagonal
line 2, 1, 2, 6, 1         # vertical line
line 0, 3, 7, 3, 0         # erase a horizontal line segment
```

### `clr`

Clears the entire canvas to `0` (all pixels off).

```basic
clr
```

### Viewing the canvas with `iz-test`

With `--canvas`, `iz-test` prints a `CANVAS WxH` header followed by one row
per scanline. `#` means the pixel is set and `.` means it is clear.

For example:

```basic
point 1, 1, 1
line 0, 7, 7, 0, 1
```

with `-s 8x8 --canvas` produces:

```text
CANVAS 8x8
.......#
.#....#.
.....#..
....#...
...#....
..#.....
.#......
#.......
```

---

## 10. Errors and Debugging

Error messages start with a category:

- `ERROR COMPILE SYNTAX ...`: source syntax error, usually with a line number
- `ERROR COMPILE SEMANTIC ...`: invalid names, declarations, structure or
  function usage, usually with a line number
- `ERROR RUNTIME pc=N: ...`: runtime error at compiled instruction `N`
- `ERROR LOAD: ...`: invalid compiled binary file
- `ERROR SAVE: ...`: failure writing a compiled binary file

### Common compile-time errors

| Message | Typical cause |
|---|---|
| `SYNTAX` | Malformed statement or expression, missing/trailing tokens |
| `duplicate name` | Same name used by any two variables, arrays or subs |
| `undefined variable` | Variable was never declared |
| `variable used before declaration` | Use appears earlier in source than its `dim` or parameter |
| `local variable not accessible` | A subroutine tries to use another subroutine's local |
| `undefined array` | `get`/`set` refers to a name not declared with `array` |
| `array access must use get/set` | Array name used inside an expression |
| `FUNCTION_UNDEFINED` | Unknown evaluator-z function name |
| `FUNCTION_PARAM_MISMATCH` | Wrong number of function arguments |
| `wrong number of arguments for sub` | `gosub` argument count differs from `sub` parameters |
| `break outside loop` | `break` not inside `for`/`while` |
| `return outside sub` | `return` at top level |
| `unexpected elseif/else` | Branch without matching `if`, or after `else` |
| `next without matching for` | Missing `for`, or wrong `next` variable |
| `unclosed block` / `missing endsub` | A block is missing its closing statement |

### Common runtime errors

| Error code | Meaning |
|---|---|
| `DIVISION_BY_ZERO` | Division, modulo or integer division by zero |
| `DOMAIN_ERROR` | Function input outside its domain |
| `NUMERIC_OVERFLOW` | Result overflowed the numeric range |
| `INTEGRATION_TIMEOUT` | `int` did not converge within its iteration limit |
| `SERIES_TIMEOUT` | `sum` or `prd` exceeded its iteration limit |
| `ARRAY_SIZE_ERROR` | Array size converted to an integer `<= 0`, or invalid number |
| `ARRAY_INDEX_ERROR` | Array index out of bounds or invalid number |
| `ARRAY_NOT_INITIALIZED` | Array used before its `array` statement executed |
| `ARRAY_ALREADY_DEFINED` | `array` statement executed a second time |
| `CALL_STACK_OVERFLOW` | Too many nested `gosub` calls |
| `RETURN_STACK_EMPTY` | Return executed with no active call |
| `LOOP_STACK_EMPTY` | Loop control state missing |
| `COORDINATE_ERROR` | Non-finite or invalid drawing coordinate/color |
| `STEP_LIMIT` | `iz-test` execution step limit reached |

### Debugging tips

- Use `-l` to inspect compiled IZ and EZ instructions and verify jump targets.
- Use `--header` to inspect the compiled program counts.
- Use `--var name` and `--array name` to inspect state after a run.
- Use `--globals` when you want to see all global scalar values.
- If a script appears to hang, check for `step = 0` in a `for` loop or a
  condition that never becomes false, then use `--max-steps N` while testing.

---

## 11. Complete Examples

### Example 1: Sum and average

```basic
# Compute the sum and average of 1..10
dim sum = 0
dim i = 0
for i = 1 to 10
  sum = sum + i
next i
dim average = sum / 10
```

```sh
iz-test -r --var sum --var average script.iz
```

```text
HALT end
VAR sum = 55
VAR average = 5.5
```

### Example 2: Array of squares

```basic
array squares(5)
dim i = 0
dim v = 0
for i = 0 to 4
  set squares(i) = i * i
next i
get v = squares(3)
```

```sh
iz-test -r --var v --array squares script.iz
```

```text
HALT end
VAR v = 9
ARRAY squares = 0 1 4 9 16
```

### Example 3: Recursive factorial

```basic
dim result = 1

sub fact(k)
  if k <= 1
    result = 1
    return
  endif
  gosub fact(k - 1)
  result = result * k
endsub

gosub fact(5)
```

```sh
iz-test -r --var result script.iz
```

```text
HALT end
VAR result = 120
```

### Example 4: Find the first value satisfying a condition

```basic
dim i = 0
dim found = -1

for i = 1 to 20
  if i * i > 50
    found = i
    break
  endif
next i
```

`found` becomes `8` and the loop stops before reaching `20`.

### Example 5: Draw a simple frame and diagonal

```basic
clr

# Frame
line 0, 0, 15, 0, 1
line 0, 15, 15, 15, 1
line 0, 0, 0, 15, 1
line 15, 0, 15, 15, 1

# Diagonals
line 0, 0, 15, 15, 1
line 0, 15, 15, 0, 1
```

```sh
iz-test -r --canvas -s 16x16 frame.iz
```

### Example 6: Draw points from an array

```basic
array xs(4)
set xs(0) = 1
set xs(1) = 3
set xs(2) = 5
set xs(3) = 7

dim i = 0
dim x = 0
for i = 0 to 3
  get x = xs(i)
  point x, 2, 1
next i
```

With `-s 9x4 --canvas`, row `y = 2` contains pixels at `x = 1, 3, 5, 7`.

---

## 12. Quick Reference

### Statement summary

| Statement | Syntax |
|---|---|
| Comment | `# comment` |
| Assignment | `var = expr` |
| Declaration | `dim a = expr, b, c = expr` |
| Array declaration | `array name(sizeExpr)` |
| Array write | `set name(indexExpr) = valueExpr` |
| Array read | `get var = name(indexExpr)` |
| If | `if expr` / `elseif expr` / `else` / `endif` |
| While | `while expr` / `endwhile` |
| For | `for var = begin to end [step step]` / `next var` |
| Subroutine | `sub name(params)` / `endsub` |
| Call | `gosub name(args)` |
| Break loop | `break` |
| Return from sub | `return` |
| Stop program | `stop` |
| Draw pixel | `point x, y, color` |
| Draw line | `line x1, y1, x2, y2, color` |
| Clear canvas | `clr` |

### Rules to remember

- One statement per line; keywords are lowercase and case-sensitive.
- All names (scalars, parameters, locals, arrays, subs) are unique across the
  whole program.
- Declare a variable in the source before using it.
- Globals start at `0` at program start; locals start at `0` at each call.
- `dim` assigns its initializer only when reached.
- Expression `=` is comparison; assignment is a statement.
- Arrays are global, zero-based, allocated at runtime by `array`, and accessed
  only with `set` and `get`.
- `break` exits the innermost loop; `return` exits the current subroutine;
  `stop` exits the whole program.
- `for` bounds and step are evaluated once; `step = 0` is not checked.
- Canvas coordinates are floored; color `0` clears, non-zero sets.
- Invalid array sizes/indices, division by zero and domain errors are runtime
  errors; invalid names, syntax and control-flow structure are compile-time
  errors.
