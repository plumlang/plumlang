# Plumlang bytecode

The compiler (`src/compiler/`) turns a checked program into bytecode, which
the virtual machine (`src/vm/`) runs. `plum dis file.plum` prints it.

## Functions and chunks

Every function, and the top level of the program (`<main>`), compiles to a
**chunk**:

- **code**: a sequence of instructions, each a one-byte opcode followed by
  its operands, each a little-endian 16-bit number;
- **constants**: the numbers, strings and functions the code uses, each
  stored once;
- **lines**: the source line of every instruction, stored as runs, for
  error messages and stack traces.

A function also records its parameter count and its **slot count**: the
number of local variables it needs at once. Parameters take the first
slots; a block's variables take the next free ones and give them back when
the block ends.

## Variables

| Where it is declared | Where it lives | Instructions |
|---|---|---|
| Module level (`plant`, `root`, `branch`) | a global slot, numbered in declaration order | `GET_GLOBAL`, `SET_GLOBAL` |
| Inside a function, or in a block at the top level | a local slot of the running function | `GET_LOCAL`, `SET_LOCAL` |

Module functions are put in their global slots before the first statement
runs, which is how a function can be called before its declaration.

## The stack

Instructions work on a stack of values. `ADD_INT` pops two ints and pushes
their sum; `CALL n` finds the function under its `n` arguments, runs it, and
leaves its result in their place. Every value on the stack, in a slot or in
a constant pool owns one reference to its object (spec 11.2).

## Types decide the instruction

The type checker has proven every operand's type, so the compiler picks a
typed instruction: `ADD_INT` or `ADD_FLOAT`, `LT_INT`, `LT_FLOAT` or
`LT_STR`. The one implicit conversion, int to float, is a separate
`INT_TO_FLOAT` wherever the checker allowed it. The VM never looks at a
value's type to decide what to do.

A value that may hold `none` becoming a `Json` (spec 3.9) is followed by
`TO_JSON`, which makes each `none` in it a JSON null, looking only as many
levels into lists, map values and tuples as its type has: `plant j: Json =
xs` with `xs: list[int?]` looks one level down. Its operand is that depth
times two, plus one when the value becomes a `Json?`, whose own `none`
stays `none`. A `none` written where a `Json` is expected compiles to
`NONE`, `TO_JSON 0`.

Where an operand is a literal or a variable, it is often an operand of the
instruction rather than a value on the stack, which saves instructions in
hot loops. Each form exists only for ints or floats, which the checker has
proven, and gives the same results and the same errors, at the same line,
as the plain instruction:

| Form | Example | Instead of |
|---|---|---|
| `_K`: the right operand is a constant | `n % 2`: `MOD_INT_K` | `CONST`, `MOD_INT` |
| `_L`: the right operand is a local | `x * y`: `MUL_FLOAT_L` | `GET_LOCAL`, `MUL_FLOAT` |
| `_LK`: a local and a literal from -32768 to 32767, held by the instruction itself, pushed | `i + 1`: `ADD_INT_LK` | `GET_LOCAL`, `CONST`, `ADD_INT` |
| `LOCAL_`, `GLOBAL_`: change a variable in place | `n += 1`, `n = n // 2`: `LOCAL_ADD_INT_K`, `LOCAL_FLOORDIV_INT_K` | `GET_LOCAL`, `CONST`, `ADD_INT`, `SET_LOCAL` |
| `JUMP_IF_NOT_`: compare and jump, for `if` and `while` | `while i < n`: `JUMP_IF_NOT_LT_INT` | `LT_INT`, `JUMP_IF_FALSE` |

The int forms that take a constant for `//` and `%` are used only when the
constant is above 0, so they never divide by zero or overflow. An int
literal in float arithmetic becomes a float constant at compile time, as
`INT_TO_FLOAT` would make it at run time. A condition `a and b` compiles
to one jump out per operand, with no `good` or `bad` left to pop. The
local forms read the running function's own slots, so a variable a
closure captured (which lives in a cell) uses the plain instructions.

## Building text

An interpolated string pushes the text of each part and joins them with
one `BUILD_STRING`; so does a chain of `+` on strings (`a + b + "{c}"`),
rather than making a new string for every `+`. A part that is an int or
a bool with no format, or a str with none, is pushed as it is, and
`BUILD_TEXT` joins the parts instead: a constant string, one letter per
part (`s` str, `i` int, `b` bool), says what each one is, and it writes
the text of the ints and bools straight into the result, with no string
made for each (#122). Their text can't fail or run code, so making it at
the end changes nothing a program sees; a part with a format, or of any
other type, still gets its own `TO_STRING`, in order. A part whose width or
precision comes from an expression, `"{x:<{w}.{p}}"`, pushes those ints
after the value and gets `TO_STRING_SIZED` instead: its format constant is
`<{}.{}`, and the VM checks each int's range and writes it in place of its
`{}`.

`s += text` and `s = s + text`, on a str local or module variable, push
the pieces of `text` the same way and then `APPEND_LOCAL` or
`APPEND_GLOBAL`, which adds them to `s` itself. When `s` is the string's
only owner (its count is 1) and the string isn't frozen, its buffer grows
in place, by half again each time it is full, so a loop adding a line at
a time is linear rather than quadratic. Otherwise `s` gets a new string
(copy-on-write), so another holder of the old one never sees a change.
The compiler freezes its constant strings. A module variable uses
`APPEND_GLOBAL` only when computing `text` makes no call, which could
change the variable before it is read; a captured variable (in a cell)
and a field use the plain instructions.

## References

Every value on the stack or in a slot holds a reference to its object
(spec 11.2), so pushing a local's copy counts one and popping it lets
it go. Some instructions avoid that (#122):

| Form | Example | Instead of |
|---|---|---|
| A list, str or map read in its local slot, not pushed | `xs[i]`: `INDEX_LIST_LL`; `xs[i + 1]`: `INDEX_LIST_L`; `len(s)`: `LEN_L` | `GET_LOCAL`, ..., `INDEX_LIST` or `CALL_BUILTIN len` |
| A local's last read moves it | `f(xs)` where `xs` isn't read again: `MOVE_LOCAL` | `GET_LOCAL` |

Only the running function can assign to its locals (a closure's
variable lives in a cell, and uses the plain instructions), so a local
read after its index is computed is still the same list.

`MOVE_LOCAL` pushes the value and leaves none in the slot. After a
function is compiled, a liveness analysis of its bytecode
(`src/compiler/moves.c`) turns into `MOVE_LOCAL` each `GET_LOCAL` after
which no path reads that slot before writing it; inside a `try`, the
handler counts as a path from every instruction. A list passed on its
last use then reaches the function with one owner, which changes it in
place instead of copying it first, and nothing is counted or released
for the copy. It is done only for slots that hold numbers, strings and
collections of them: freeing an object can be seen (its weak references
read none, a file closes), and the program must not see it happen before
the variable goes. `RETURN_LOCAL` always moves: the slot goes with the
frame.

## Range loops

`for i in a..b` uses no range object: `i` and a hidden end value live in
neighbouring slots. `FOR_RANGE` before the body skips the loop when `i` is
already past the end; `FOR_NEXT` after the body adds one and jumps back to
the body while the new `i` is still in the range, so each time round runs
one loop instruction. It checks before adding, so a range ending at the
largest int (`a..=b`) cannot overflow.

A range with a step, `for i in a..b step s`, keeps the step in a third
slot and uses `FOR_STEP` and `FOR_STEP_NEXT` instead, which go up or down
by the step's sign; a step of 0 is a `ValueError` in `FOR_STEP`. A plain
range keeps the two instructions above, so it costs nothing extra.
`list(a..b step s)` passes the step to `CALL_BUILTIN` as a fourth value.

## Superinstructions

Counting the instruction pairs the benchmarks and examples run (a build
with `-DPLUM_OP_COUNTS=1` and `bench/oppairs.py`, bench/README.md,
"Superinstructions (#123)") showed which pairs to join. Each of these
does the work of two or more instructions, with the same results, the
same errors at the same lines, and the same step count (a `while`
counts a step each time round, as the jump back to its test did):

| Form | Example | Instead of |
|---|---|---|
| `x % k == 0` (or `!= 0`) in a condition, an int local and a literal from 1 to 32767 | `if n % 2 == 0`: `JUMP_IF_NOT_MOD_EQ0_LK` | `MOD_INT_LK`, `JUMP_IF_NOT_EQ_INT_K` |
| `+=` / `-=` of any int on an int local | `s += a[i] * b[i]`: `LOCAL_ADD_INT` | `GET_LOCAL`, ..., `ADD_INT`, `SET_LOCAL` |
| local op local, two ints or two floats, for `+ - *` | `x * x`: `MUL_FLOAT_LL` | `GET_LOCAL`, `MUL_FLOAT_L` |
| `while` on an int local against a literal, tested again at the bottom | `while n != 1`: `LOOP_IF_NE_INT_LK` | `LOOP`, `JUMP_IF_NOT_NE_INT_LK` |

`LOCAL_ADD_INT` reads the local after computing the value it adds; only
the running function can assign to its locals, so the value read is the
same, and an overflow error names the same two numbers in the same
order. A `while` loop of the last kind keeps its test at the top too, for
the first time round and for `continue`.

## Fields and method calls

An object stores its fields in one array, the parent tree's fields first,
so a field's position is fixed for its tree and every tree extending it:
`obj.x` is `GET_FIELD` with that position, never a lookup by name. When
the object is in a local slot of the running function (`self`, a
parameter, a variable no closure captured), the instruction names the
slot too, and nothing is pushed or counted for the object:

| Form | Example | Instead of |
|---|---|---|
| `GET_FIELD_L` | `self.r` | `GET_LOCAL`, `GET_FIELD` |
| `SET_FIELD_L` | `self.w = side` | `GET_LOCAL`, value, `SET_FIELD` |
| `FIELD_ADD_INT_K`, `FIELD_SUB_FLOAT_L`, ... | `self.count += 1`, `self.total -= x` | `GET_LOCAL`, `GET_LOCAL`, `GET_FIELD`, `ADD_INT_K`, `SET_FIELD` |

The in-place forms exist for `+=` and `-=` on an int or float field, with
an int or float literal or local on the right; they give the same results
and errors, at the same line, as the plain instructions. Anything else
(`?.`, a weak field, an object that isn't in a plain local) uses
`GET_FIELD` and `SET_FIELD`.

Every method name has a number, and every tree a table from those numbers
to the functions its objects run: its own methods, then its parent's,
then its traits' defaults. `INVOKE` takes the method from the table of
the object's own tree, so an override or a trait's implementation is
found with one array index, whatever the variable's type. When the
compiler knows which function will run, the call names it directly:
`CALL_METHOD n` calls the program's method function `n`, with no table.
That is the case when the receiver's type is a tree and no tree in the
whole program that extends it overrides the method, and for `super` and
`init` calls. A trait's type, an overridden method and code typed in the
REPL (a later entry may add a tree that overrides) keep `INVOKE`.

A method's frame has the object as slot 0 (`self`) and its arguments in
the next slots, where the caller pushed them; nothing sits under the
object (a plain function call has the function there), and the result
takes the object's place. Bytecode is never changed while it runs: there
are no inline caches to write, so isolates can share it (#150).

## Tuples

A tuple (spec 3.8) is made by `BUILD_TUPLE` from the values on the stack,
in one allocation with its items inside it; it never changes, so it has
no copy-on-write. `t.0` is `TUPLE_ITEM`, and `<` on two tuples is one
`ORDER_TUPLE`, whose operand says which comparison; `==` is the generic
`EQ`.

Taking a tuple apart (`plant (q, r) = divmod(a, b)`, `for (k, v) in
pairs`) pushes the tuple and runs `UNPACK`, which replaces it with its
items, the first deepest; the names are then stored last first, nested
patterns unpacking again in their turn. When nothing else holds the
tuple, as with a function's result taken apart at once, `UNPACK` moves
the items out instead of counting a reference to each, and frees the
tuple. A tuple written out where it is taken apart, `(a, b) = (b, a)`
or `plant (x, y) = (1, 2)`, is never made: each item is pushed and
stored, all of them before any name changes, so a swap works. A match
on a tuple reads each item with `TUPLE_ITEM` into a hidden local and
tries the item's own pattern on it.

## Coverage

`plum test --coverage` ([test.md](test.md#coverage)) compiles the user's
own modules with a `COVER` instruction before each statement, before the
expression of a `=> expression` function, and before each `match` arm's
value. Its two operands are the high and low 16 bits of a probe number;
the compiled program lists each probe's module and line, and the VM adds
one to the probe's counter in the run's options each time it runs. Calls
aren't inlined in such a build, so a small function's lines are counted
where it is written.

Every other build has no `COVER` instruction at all: the code the
interpreter runs, and so its speed, is the same as if coverage didn't
exist. The only trace in the run loop is one more `case`, which a jump
table dispatches at no cost to the others.

## Instructions

Jump distances are relative to the instruction after the jump. Generated
from `src/compiler/opcodes.h` by `make bytecode-doc`; `make test` checks it.

<!-- opcodes:begin -->
| # | Instruction | Operands | What it does |
|---|---|---|---|
| 0 | `CONST` | 1 | push constant [a] |
| 1 | `NONE` | 0 | push none |
| 2 | `TRUE` | 0 | push good |
| 3 | `FALSE` | 0 | push bad |
| 4 | `POP` | 0 | drop the top value |
| 5 | `DUP` | 0 | push a copy of the top value |
| 6 | `GET_LOCAL` | 1 | push local slot [a] |
| 7 | `MOVE_LOCAL` | 1 | push local slot [a] on its last use, leaving none there (#122) |
| 8 | `SET_LOCAL` | 1 | pop into local slot [a] |
| 9 | `BOX_LOCAL` | 1 | put local [a] in a cell, for closures to share |
| 10 | `GET_CELL` | 1 | push the value in local [a]'s cell |
| 11 | `SET_CELL` | 1 | pop into local [a]'s cell |
| 12 | `GET_CAPTURE` | 1 | push captured variable [a] of the running closure |
| 13 | `SET_CAPTURE` | 1 | pop into captured variable [a] of the running closure |
| 14 | `GET_SELF` | 0 | push the running function itself (a nested function calling itself) |
| 15 | `MAKE_CLOSURE` | 1 | a closure of function constant [a], capturing what it lists |
| 16 | `GET_GLOBAL` | 1 | push global slot [a] |
| 17 | `SET_GLOBAL` | 1 | pop into global slot [a] |
| 18 | `ADD_INT` | 0 | a + b |
| 19 | `SUB_INT` | 0 | a - b |
| 20 | `MUL_INT` | 0 | a * b |
| 21 | `FLOORDIV_INT` | 0 | a // b |
| 22 | `MOD_INT` | 0 | a % b, with the sign of b |
| 23 | `POW_INT` | 0 | a ** b, b >= 0 |
| 24 | `NEG_INT` | 0 | -a |
| 25 | `BAND` | 0 | a & b |
| 26 | `BOR` | 0 | a  |
| 27 | `BXOR` | 0 | a ^ b |
| 28 | `BNOT` | 0 | ~a |
| 29 | `SHL` | 0 | a << b, 0 <= b <= 63 |
| 30 | `SHR` | 0 | a >> b (arithmetic), 0 <= b <= 63 |
| 31 | `LT_INT` | 0 | a < b |
| 32 | `LE_INT` | 0 | a <= b |
| 33 | `GT_INT` | 0 | a > b |
| 34 | `GE_INT` | 0 | a >= b |
| 35 | `EQ_INT` | 0 | a == b |
| 36 | `NE_INT` | 0 | a != b |
| 37 | `ADD_INT_K` | 1 | a + int constant [a] |
| 38 | `SUB_INT_K` | 1 | a - int constant [a] |
| 39 | `MUL_INT_K` | 1 | a * int constant [a] |
| 40 | `FLOORDIV_INT_K` | 1 | a // int constant [a], which is above 0 |
| 41 | `MOD_INT_K` | 1 | a % int constant [a], which is above 0 |
| 42 | `ADD_INT_L` | 1 | a + int local [a] |
| 43 | `SUB_INT_L` | 1 | a - int local [a] |
| 44 | `MUL_INT_L` | 1 | a * int local [a] |
| 45 | `ADD_INT_LK` | 2 | push int local [a] + [b] |
| 46 | `SUB_INT_LK` | 2 | push int local [a] - [b] |
| 47 | `MUL_INT_LK` | 2 | push int local [a] * [b] |
| 48 | `FLOORDIV_INT_LK` | 2 | push int local [a] // [b], which is above 0 |
| 49 | `MOD_INT_LK` | 2 | push int local [a] % [b], which is above 0 |
| 50 | `ADD_INT_LL` | 2 | push int local [a] + int local [b] |
| 51 | `SUB_INT_LL` | 2 | push int local [a] - int local [b] |
| 52 | `MUL_INT_LL` | 2 | push int local [a] * int local [b] |
| 53 | `LOCAL_ADD_INT_K` | 2 | int local [a] += int constant [b] |
| 54 | `LOCAL_SUB_INT_K` | 2 | int local [a] -= int constant [b] |
| 55 | `LOCAL_MUL_INT_K` | 2 | int local [a] *= int constant [b] |
| 56 | `LOCAL_FLOORDIV_INT_K` | 2 | int local [a] //= int constant [b], which is above 0 |
| 57 | `LOCAL_MOD_INT_K` | 2 | int local [a] %= int constant [b], which is above 0 |
| 58 | `LOCAL_ADD_INT_L` | 2 | int local [a] += int local [b] |
| 59 | `LOCAL_SUB_INT_L` | 2 | int local [a] -= int local [b] |
| 60 | `LOCAL_ADD_INT` | 1 | int local [a] += the int popped (#123) |
| 61 | `LOCAL_SUB_INT` | 1 | int local [a] -= the int popped (#123) |
| 62 | `GLOBAL_ADD_INT_K` | 2 | int global [a] += int constant [b] |
| 63 | `GLOBAL_SUB_INT_K` | 2 | int global [a] -= int constant [b] |
| 64 | `GLOBAL_ADD_INT_L` | 2 | int global [a] += int local [b] |
| 65 | `GLOBAL_SUB_INT_L` | 2 | int global [a] -= int local [b] |
| 66 | `ADD_FLOAT` | 0 | a + b |
| 67 | `SUB_FLOAT` | 0 | a - b |
| 68 | `MUL_FLOAT` | 0 | a * b |
| 69 | `DIV_FLOAT` | 0 | a / b |
| 70 | `FLOORDIV_FLOAT` | 0 | floor(a / b) |
| 71 | `MOD_FLOAT` | 0 | a % b, with the sign of b |
| 72 | `POW_FLOAT` | 0 | a ** b |
| 73 | `NEG_FLOAT` | 0 | -a |
| 74 | `LT_FLOAT` | 0 | a < b |
| 75 | `LE_FLOAT` | 0 | a <= b |
| 76 | `GT_FLOAT` | 0 | a > b |
| 77 | `GE_FLOAT` | 0 | a >= b |
| 78 | `EQ_FLOAT` | 0 | a == b |
| 79 | `NE_FLOAT` | 0 | a != b |
| 80 | `ADD_FLOAT_K` | 1 | a + float constant [a] |
| 81 | `SUB_FLOAT_K` | 1 | a - float constant [a] |
| 82 | `MUL_FLOAT_K` | 1 | a * float constant [a] |
| 83 | `DIV_FLOAT_K` | 1 | a / float constant [a] |
| 84 | `ADD_FLOAT_L` | 1 | a + float local [a] |
| 85 | `SUB_FLOAT_L` | 1 | a - float local [a] |
| 86 | `MUL_FLOAT_L` | 1 | a * float local [a] |
| 87 | `DIV_FLOAT_L` | 1 | a / float local [a] |
| 88 | `ADD_FLOAT_LL` | 2 | push float local [a] + float local [b] |
| 89 | `SUB_FLOAT_LL` | 2 | push float local [a] - float local [b] |
| 90 | `MUL_FLOAT_LL` | 2 | push float local [a] * float local [b] |
| 91 | `INT_TO_FLOAT` | 0 | convert the top value |
| 92 | `CONCAT` | 0 | a + b for strings |
| 93 | `LT_STR` | 0 | a < b by code point |
| 94 | `LE_STR` | 0 | a <= b by code point |
| 95 | `GT_STR` | 0 | a > b by code point |
| 96 | `GE_STR` | 0 | a >= b by code point |
| 97 | `TO_STRING` | 1 | text of the top value, with format constant [a] (0xFFFF: none) |
| 98 | `TO_STRING_SIZED` | 2 | text of the value under [b] ints, by format [a] with {} for them |
| 99 | `BUILD_STRING` | 1 | join the top [a] strings |
| 100 | `BUILD_TEXT` | 2 | join the top [a] values as text: constant [b] says each one's type (s str, i int, b bool) |
| 101 | `APPEND_LOCAL` | 2 | str local [a] += the top [b] strings, in place if it has one owner |
| 102 | `APPEND_GLOBAL` | 2 | str global [a] += the top [b] strings, in place if it has one owner |
| 103 | `BUILD_MAP` | 1 | a map of the top [a] key, value pairs |
| 104 | `INDEX_STR` | 0 | the character at str[index], or an index error |
| 105 | `INDEX_MAP` | 0 | map[key], or a missing-key error |
| 106 | `BUILD_LIST` | 1 | a list of the top [a] values |
| 107 | `INDEX_LIST` | 0 | list[index], or an index error |
| 108 | `INDEX_LIST_L` | 1 | local [a][index] for a list in a local, which isn't pushed or counted |
| 109 | `INDEX_LIST_LL` | 2 | local [a][local [b]] for a list and an int in locals, nothing counted |
| 110 | `LEN_L` | 1 | len() of the str, list, map or set in local [a], which isn't pushed or counted |
| 111 | `SLICE` | 1 | list or str [low..high] as a new one: ..= if [a] & 1, to the end if [a] & 2 |
| 112 | `CONTAINS` | 0 | item in collection |
| 113 | `CONCAT_LIST` | 0 | a + b for lists |
| 114 | `METHOD` | 2 | call method [a] with [b] arguments on the value under them |
| 115 | `METHOD_LOCAL` | 3 | call method [b] with [c] arguments on local [a] in place |
| 116 | `METHOD_GLOBAL` | 3 | call method [b] with [c] arguments on global [a] in place |
| 117 | `METHOD_CAPTURE` | 3 | call method [b] with [c] arguments on captured variable [a] in place |
| 118 | `SET_INDEX_LOCAL` | 1 | local [a][index] = value, in place |
| 119 | `SET_INDEX_GLOBAL` | 1 | global [a][index] = value, in place |
| 120 | `SET_INDEX_CAPTURE` | 1 | captured variable [a][index] = value, in place |
| 121 | `SET_PATH_LOCAL` | 2 | local [a], [b] keys down: set the item, copying shared levels |
| 122 | `SET_PATH_GLOBAL` | 2 | global [a], [b] keys down: set the item, copying shared levels |
| 123 | `SET_PATH_CAPTURE` | 2 | captured variable [a], [b] keys down: set the item |
| 124 | `SET_PATH_FIELD` | 2 | object.field [a], [b] keys down: set the item, copying shared levels |
| 125 | `METHOD_PATH_FIELD` | 3 | method [b] on the item [c / 256] keys into object.field [a], [c % 256] arguments |
| 126 | `METHOD_PATH_LOCAL` | 3 | method [b] on the item [c / 256] keys into local [a], [c % 256] arguments |
| 127 | `METHOD_PATH_GLOBAL` | 3 | method [b] on the item [c / 256] keys into global [a], [c % 256] arguments |
| 128 | `METHOD_PATH_CAPTURE` | 3 | method [b] on the item [c / 256] keys into captured variable [a], [c % 256] arguments |
| 129 | `FOR_EACH` | 3 | next item of local [a] (position in [a+1]) into local [b], or jump forward [c] |
| 130 | `FOR_EACH2` | 3 | next position and item of local [a] into locals [b], [b+1], or jump [c] |
| 131 | `BUILD_TUPLE` | 1 | a tuple of the top [a] values |
| 132 | `TUPLE_ITEM` | 1 | item [a] of the tuple on top |
| 133 | `UNPACK` | 1 | replace the tuple on top with its [a] items, the first deepest |
| 134 | `ORDER_TUPLE` | 1 | order two tuples item by item: a < b, <=, >, >= for [a] 0 to 3 |
| 135 | `NEW_OBJECT` | 2 | an object of tree constant [a] from its [b] fields on the stack |
| 136 | `GET_FIELD` | 1 | field [a] of the object on top |
| 137 | `SET_FIELD` | 1 | object.field [a] = value (shared: every holder sees it) |
| 138 | `GET_FIELD_L` | 2 | field [b] of the object in local [a] |
| 139 | `SET_FIELD_L` | 2 | pop into field [b] of the object in local [a] |
| 140 | `FIELD_ADD_INT_K` | 3 | int field [b] of the object in local [a] += int constant [c] |
| 141 | `FIELD_SUB_INT_K` | 3 | int field [b] of the object in local [a] -= int constant [c] |
| 142 | `FIELD_ADD_INT_L` | 3 | int field [b] of the object in local [a] += int local [c] |
| 143 | `FIELD_SUB_INT_L` | 3 | int field [b] of the object in local [a] -= int local [c] |
| 144 | `FIELD_ADD_FLOAT_K` | 3 | float field [b] of the object in local [a] += float constant [c] |
| 145 | `FIELD_SUB_FLOAT_K` | 3 | float field [b] of the object in local [a] -= float constant [c] |
| 146 | `FIELD_ADD_FLOAT_L` | 3 | float field [b] of the object in local [a] += float local [c] |
| 147 | `FIELD_SUB_FLOAT_L` | 3 | float field [b] of the object in local [a] -= float local [c] |
| 148 | `IS_TREE` | 1 | is the top value an object of tree constant [a] or one extending it |
| 149 | `WEAK` | 0 | the top value as a weak reference (an object's weak box; none stays none) |
| 150 | `UNWEAK` | 0 | a weak reference's object, or none if it is gone |
| 151 | `IS_TRAIT` | 1 | does the top value's tree have the trait named by constant [a] |
| 152 | `INVOKE` | 2 | call method [a] of the object under [b] arguments, the object as self |
| 153 | `INVOKE_FROM` | 3 | call tree constant [a]'s method [b] (super, init) with [c] arguments |
| 154 | `CALL_METHOD` | 2 | call program method [a], found when compiling, the object under [b] args |
| 155 | `EQ` | 0 | a == b, for any two values |
| 156 | `NE` | 0 | a != b, for any two values |
| 157 | `NOT` | 0 | not a |
| 158 | `IS_NONE` | 0 | a == none |
| 159 | `JUMP` | 1 | jump forward [a] bytes |
| 160 | `JUMP_IF_FALSE` | 1 | pop; jump forward [a] bytes if bad |
| 161 | `JUMP_IF_FALSE_KEEP` | 1 | jump forward [a] bytes if bad, keeping the value |
| 162 | `JUMP_IF_TRUE_KEEP` | 1 | jump forward [a] bytes if good, keeping the value |
| 163 | `JUMP_IF_NOT_NONE_KEEP` | 1 | jump forward [a] bytes unless none, keeping the value |
| 164 | `JUMP_IF_NONE_KEEP` | 1 | jump forward [a] bytes if none, keeping the value |
| 165 | `JUMP_IF_NOT_LT_INT` | 1 | pop two ints; jump forward [a] bytes unless a < b |
| 166 | `JUMP_IF_NOT_LE_INT` | 1 | pop two ints; jump forward [a] bytes unless a <= b |
| 167 | `JUMP_IF_NOT_GT_INT` | 1 | pop two ints; jump forward [a] bytes unless a > b |
| 168 | `JUMP_IF_NOT_GE_INT` | 1 | pop two ints; jump forward [a] bytes unless a >= b |
| 169 | `JUMP_IF_NOT_EQ_INT` | 1 | pop two ints; jump forward [a] bytes unless a == b |
| 170 | `JUMP_IF_NOT_NE_INT` | 1 | pop two ints; jump forward [a] bytes unless a != b |
| 171 | `JUMP_IF_NOT_LT_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a < b |
| 172 | `JUMP_IF_NOT_LE_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a <= b |
| 173 | `JUMP_IF_NOT_GT_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a > b |
| 174 | `JUMP_IF_NOT_GE_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a >= b |
| 175 | `JUMP_IF_NOT_EQ_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a == b |
| 176 | `JUMP_IF_NOT_NE_FLOAT` | 1 | pop two floats; jump forward [a] bytes unless a != b |
| 177 | `JUMP_IF_NOT_LT_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a < constant [a] |
| 178 | `JUMP_IF_NOT_LE_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a <= constant [a] |
| 179 | `JUMP_IF_NOT_GT_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a > constant [a] |
| 180 | `JUMP_IF_NOT_GE_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a >= constant [a] |
| 181 | `JUMP_IF_NOT_EQ_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a == constant [a] |
| 182 | `JUMP_IF_NOT_NE_INT_K` | 2 | pop a (int); jump forward [b] bytes unless a != constant [a] |
| 183 | `JUMP_IF_NOT_LT_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a < constant [a] |
| 184 | `JUMP_IF_NOT_LE_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a <= constant [a] |
| 185 | `JUMP_IF_NOT_GT_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a > constant [a] |
| 186 | `JUMP_IF_NOT_GE_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a >= constant [a] |
| 187 | `JUMP_IF_NOT_EQ_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a == constant [a] |
| 188 | `JUMP_IF_NOT_NE_FLOAT_K` | 2 | pop a (float); jump forward [b] bytes unless a != constant [a] |
| 189 | `JUMP_IF_NOT_LT_INT_LK` | 3 | jump [c] unless int local [a] < [b] |
| 190 | `JUMP_IF_NOT_LE_INT_LK` | 3 | jump [c] unless int local [a] <= [b] |
| 191 | `JUMP_IF_NOT_GT_INT_LK` | 3 | jump [c] unless int local [a] > [b] |
| 192 | `JUMP_IF_NOT_GE_INT_LK` | 3 | jump [c] unless int local [a] >= [b] |
| 193 | `JUMP_IF_NOT_EQ_INT_LK` | 3 | jump [c] unless int local [a] == [b] |
| 194 | `JUMP_IF_NOT_NE_INT_LK` | 3 | jump [c] unless int local [a] != [b] |
| 195 | `JUMP_IF_NOT_MOD_EQ0_LK` | 3 | jump [c] unless int local [a] % [b] == 0, [b] above 0 |
| 196 | `JUMP_IF_NOT_MOD_NE0_LK` | 3 | jump [c] unless int local [a] % [b] != 0, [b] above 0 |
| 197 | `LOOP` | 1 | jump back [a] bytes |
| 198 | `LOOP_IF_LT_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] < [b] |
| 199 | `LOOP_IF_LE_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] <= [b] |
| 200 | `LOOP_IF_GT_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] > [b] |
| 201 | `LOOP_IF_GE_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] >= [b] |
| 202 | `LOOP_IF_EQ_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] == [b] |
| 203 | `LOOP_IF_NE_INT_LK` | 3 | a step, as LOOP; jump back [c] if int local [a] != [b] |
| 204 | `FOR_RANGE` | 3 | jump forward [c] if local [a] is past local [a+1] (<, or <= if [b]) |
| 205 | `FOR_NEXT` | 3 | if local [a] + 1 is within local [a+1] (<, or <= if [b]): add 1, jump back [c] |
| 206 | `FOR_STEP` | 3 | step local [a+2] (0: ValueError); jump forward [c] if local [a] is past local [a+1] |
| 207 | `FOR_STEP_NEXT` | 3 | if local [a] + local [a+2] is within local [a+1]: add the step, jump back [c] |
| 208 | `TRY` | 1 | until END_TRY: on an error, unwind and jump forward [a] with the error pushed |
| 209 | `END_TRY` | 1 | the last [a] tries are over |
| 210 | `THROW` | 0 | throw the error on top |
| 211 | `CALL` | 1 | call the function under [a] arguments |
| 212 | `CALL_GLOBAL` | 2 | call the function in global [a] with the [b] arguments on top |
| 213 | `CALL_SELF` | 1 | call the running function with the [a] arguments on top |
| 214 | `TAIL_SELF` | 1 | return what the running function returns for the [a] arguments on top |
| 215 | `CALL_BUILTIN` | 2 | call built-in [a] with [b] arguments |
| 216 | `SPAWN` | 1 | a task running the function under [a] arguments; push the task |
| 217 | `CALL_NATIVE` | 2 | call standard-library function [a] with [b] arguments |
| 218 | `RETURN` | 0 | return the top value |
| 219 | `RETURN_LOCAL` | 1 | return local slot [a] |
| 220 | `RETURN_ADD_INT` | 0 | return a + b |
| 221 | `RETURN_NONE` | 0 | return none |
| 222 | `TO_JSON` | 1 | nones [a] >> 1 levels into the top value become JSON nulls; [a] & 1: not a top one |
| 223 | `COVER` | 2 | count a run of coverage probe [a] * 65536 + [b] (plum test --coverage) |
<!-- opcodes:end -->
