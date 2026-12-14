# Plumlang error codes

Every compile error has a code, shown as `error[E0201]`. This page explains
each one, with an example that causes it and the fix. The same text is built
into `plum`, so it is there offline:

```text
$ plum explain E0402
E0402: Types

A value of the wrong type. The only automatic conversion is int to float;
everything else is written: `int(x)`, `float(x)`, `str(x)`.
...
```

`plum explain e0402` and `plum explain 0402` work too, and
`plum explain --list` lists every code. After the errors of a file, `plum`
names the command for their codes:

```text
1 error
For more about this error, run `plum explain E0402`.
```

| Range | Stage |
|---|---|
| E01xx | Reading the source text (lexer) |
| E02xx | Syntax (parser) |
| E03xx | Names |
| E04xx | Types |
| E05xx | Control flow |
| W02xx | Doc comments, from `plum doc` ([doc.md](doc.md)) |
| W04xx | Type warnings (the program still runs) |
| W05xx | Control-flow warnings (the program still runs) |
| E06xx | Compiling to bytecode |
| E07xx | Workers and frozen values (planned for 3.0: spec 12.5 to 12.11) |
| E08xx | Foreign functions: calling C (spec 15, [ffi.md](ffi.md)) |
| E09xx | Packages: `plum.toml`, `plum.lock`, seeding packages and the `plum add` family ([orchard.md](orchard.md)) |

Codes never change meaning. A retired code is marked retired, not reused.
A planned code is reserved for a feature the spec describes but `plum`
doesn't have yet; the compiler doesn't report it until the feature lands.
`make test` checks that every code in the compiler is documented here and
that every code documented here is still used, retired or planned. After
changing this page, run `make errors-embed` to rebuild the copy that
`plum explain` prints (`src/cli/explain_text.c`); `make test` checks that it
is up to date and that every code here can be explained.

## Characters

### E0101

The file contains bytes that are not valid UTF-8. Plumlang source files must
be UTF-8; save the file with UTF-8 encoding in your editor.

### E0102

A character that has no meaning in Plumlang, such as `@` or `$`, outside a
string or comment.

```plum
plant price = $5      # error
plant price = 5       # fix
```

### E0103

An operator from another language. Plumlang spells logic with words and has
no increment operators.

```plum
if a && !b { }        # error
if a and not b { }    # fix

count++               # error
count += 1            # fix
```

### E0104

A semicolon. A statement ends at the end of its line.

```plum
plant x = 1;          # error
plant x = 1           # fix
```

### E0105

A single-quoted string. Strings use double quotes.

```plum
plant name = 'Ada'    # error
plant name = "Ada"    # fix
```

## Numbers

### E0110

A `_` that is not between two digits. `_` only separates digits.

```plum
plant n = 1_          # error
plant n = 1__000      # error
plant n = 1_000       # fix
```

### E0111

A digit that does not exist in the number's base.

```plum
plant b = 0b102       # error: binary has only 0 and 1
plant b = 0b101       # fix
```

### E0112

A letter straight after a number.

```plum
plant n = 12abc       # error
plant n = 12          # fix
```

### E0113

`0x`, `0o` or `0b` with no digits after it.

```plum
plant mask = 0x       # error
plant mask = 0xFF     # fix
```

### E0114

An exponent with no digits.

```plum
plant big = 1e        # error
plant big = 1e9       # fix
```

### E0115

A number that starts with `0`. In some languages that means octal, so
Plumlang asks you to say which you meant.

```plum
plant mode = 0755     # error
plant mode = 755      # fix, decimal
plant mode = 0o755    # fix, octal
```

### E0116

An integer larger than the largest `int`, 9223372036854775807.

### E0117

A float too large to represent, such as `1e999`.

## Strings

### E0120

A string with no closing quote. A `"` string must end on the line it starts
on; use `"""` for text over several lines.

```plum
drop("Hello)          # error
drop("Hello")         # fix
```

### E0121

An escape that doesn't exist. The escapes are `\n` `\t` `\r` `\0` `\\` `\"`
`\{` `\}` and `\u{...}`.

```plum
drop("a\qb")          # error
drop("a\\qb")         # fix: a literal backslash
```

### E0122

`\u` without braces.

```plum
drop("A")        # error
drop("\u{41}")        # fix
```

### E0123

`\u{...}` with no digits, a non-hexadecimal digit, or more than six digits.

### E0124

`\u{...}` with a number that is not a Unicode character: above `10FFFF`, or a
surrogate (`D800` to `DFFF`).

### E0125

A `}` in a string. Braces start and end interpolation, so a literal one is
written `\}`.

```plum
drop("a } b")         # error
drop("a \} b")        # fix
```

### E0126

In a `"""` string, a line indented less than the closing `"""`. That
indentation is removed from every line, so no line may have less.

```plum
plant s = """
    first
  second              # error: indented less than the closing """
    """
```

### E0127

An interpolation with `:` but no format after it.

```plum
drop("{price:}")      # error
drop("{price:.2}")    # fix
```

### E0128

`{{` in a string. Python writes a literal brace as `{{`; in Plumlang it is
`\{` (and `\}` for `}`). A `{` always starts an interpolation, so `{{x}}`
would interpolate a set literal, which Plumlang doesn't have. A map literal
inside an interpolation, `"{{"a": 1}["a"]}"`, isn't this error: it has a
`:` before its `}`.

```plum
drop("{{x}}")         # error
drop("\{x\}")         # fix: prints {x}
```

### E0129

An interpolation format that isn't one (spec 4.10). The format is
`[[fill] align] ["0"] [width] [","] ["." precision] [type]`.

```plum
drop("{n:q}")         # error: q is not a type
drop("{n:<05}")       # error: zeros take no alignment
drop("{n:05}")        # fix: 00042
drop("{n:0>5}")       # fix: 0 as the fill, 00042
drop("{n:,x}")        # error: ',' is for decimal numbers
drop("{n:,}")         # fix: 1,234,567
```

## Brackets

### E0130

A `(`, `[` or `{` that is never closed. When the next line starts a new
statement, the error points at the open bracket.

```plum
drop((1 + 2)          # error: the first ( is never closed
drop((1 + 2))         # fix
```

### E0131

A closing bracket of the wrong kind.

```plum
plant xs = [1, 2)     # error
plant xs = [1, 2]     # fix
```

### E0132

A closing bracket with nothing to close.

```plum
plant y = 3]          # error
plant y = 3           # fix
```

## Comments

### E0140

A block comment `#[` that is never closed with `]#`. The error points at
the `#[` that opened it. Block comments nest, so every `#[` inside one
needs its own `]#`; a `]#` inside a string within the comment counts too.

```plum
#[ commented out      # error: the comment runs to the end of the file
plant x = 1

#[ commented out ]#   # fix
plant x = 1
```

## Syntax

### E0201

Something other than what the grammar allows here. The message says what was
expected and what was found.

```plum
f(x, , y)             # error: expected an expression, found ','
```

### E0202

Chained comparisons. `a < b < c` does not mean what it does in maths.

```plum
if 0 < x < 10 { }             # error
if 0 < x and x < 10 { }       # fix
```

### E0203

Chained ranges, such as `0..1..2`.

### E0204

`{}` in a value. It could be an empty block or an empty map, so the empty map
is written `{:}`.

```plum
plant ages: map[str, int] = {}     # error
plant ages: map[str, int] = {:}    # fix
```

### E0205

An `if` used as a value without `else`. A value needs a result either way.

```plum
plant label = if n == 1 { "item" }                  # error
plant label = if n == 1 { "item" } else { "items" } # fix
```

### E0206

`spawn` with something other than a function call.

```plum
spawn worker          # error
spawn worker()        # fix
```

### E0207

A positional argument after a named one.

```plum
connect(secure: good, "example.com")    # error
connect("example.com", secure: good)    # fix
```

### E0208

A type made optional twice, such as `int??`. One `?` is enough.

### E0209

An assignment whose left side cannot be assigned: only a variable, a field
or a list or map element can.

```plum
5 = x                 # error
f() += 1              # error
a?.b = 3              # error: assign through a known object instead
```

### E0210

A `plant` or `root` without a value.

```plum
plant count           # error
plant count = 0       # fix
```

### E0211

A parameter without a default after one with a default.

```plum
branch f(a: int = 1, b: int) { }    # error
branch f(b: int, a: int = 1) { }    # fix
```

### E0212

A `try` block with neither `catch` nor `finally`.

### E0213

A field written with `plant` or `root` inside a tree.

```plum
tree Point {
    plant x = 0       # error
    x: int = 0        # fix
}
```

### E0214

A `kind` with no cases.

### E0215

A `seed` after other statements. Imports go at the top of the file.

### E0216

A `{` at the start of a statement. Plumlang has no free-standing blocks;
for an empty map write `plant m = {:}`.

### E0217

A keyword used as a field's name, like `kind: Kind` or `match: str`.
Keywords can't name anything; pick another name (`kind_`, `shape_kind`).

### E0218

Code nested more than 1000 deep: brackets inside brackets, blocks inside
blocks, or a chain of more than 1000 operators (`a + b + c + ...`, each
operator counting one). Every stage of the compiler walks the program
recursively, and the limit keeps that safe. Code written by hand never
comes near it; generated code can. Split the expression with variables, or
the code into functions.

```plum
plant total = a1 + a2 + ... + a2000       # error
plant first = a1 + a2 + ... + a1000       # fix
plant total = first + a1001 + ... + a2000
```

### E0219

A function, method, lambda, kind case or function type with more than 255
parameters. Pass the values in a list, a map or a tree instead.

### E0220

A `{...}` inside a format that is neither the width nor the precision. A
nested expression may only give the width (after the fill and alignment) or
the precision (after the `.`); the rest of a format is written out.

```plum
drop("{x:{fill}<5}")        # error: the fill can't come from an expression
drop("{x:<{width}.{p}f}")  # fix: width and precision from variables
```

### E0221

A tuple written the wrong way. A tuple has two or more items (spec 3.8):
`(x)` is just `x` in brackets, so `(x,)` with one item, and `()` with
none, are mistakes, as a value or as a type. Taking a tuple apart needs
names, `_` or brackets of them, two or more: `plant (a, 1) = ...` is
an error. A tuple holds at most 255 items.

```plum
plant one = (5,)              # error
plant one = 5                 # fix
plant (name, 0) = pair        # error: a pattern of names only
plant (name, _) = pair        # fix
```

## Names

### E0301

A name that isn't declared anywhere visible. If it is close to a name that
exists, the message suggests it; names from other languages get the
Plumlang word.

```plum
plant score = 10
drop(scroe)           # error: did you mean 'score'?
print("hi")           # error: Plumlang prints with drop(...)
```

### E0302

The same name declared twice in one scope. An inner block may reuse an outer
name, but a function's body shares its parameters' scope.

```plum
branch greet(name: str) {
    plant name = "x"  # error: already declared, as a parameter
}
```

### E0303

A module variable used before the line that declares it. Functions, trees,
traits and kinds can be used anywhere in the file; variables only after
their `plant` or `root` line (inside a function body, any module variable is
visible, since the body runs later).

```plum
drop(total)           # error
plant total = 5
```

### E0304

A change to something that can't change: a `root` constant, a parameter, a
loop variable, a function or a type, or a part of a string (strings never
change: build a new one from slices and `+`).

```plum
root MAX = 100
MAX = 200             # error: declare it with 'plant' to change it

plant s = "plum"
s[0] = "P"            # error: build a new string
s = "P" + s[1..len(s)]
```

### E0305

A type that doesn't exist, or a name used as a type that isn't one.

```plum
plant s: Strng = ""   # error: did you mean 'str'?
plant b: boolean = good   # error: in Plumlang it is 'bool'
```

### E0306

`self` or `super` outside a method of a tree.

### E0307

`return` outside a function.

### E0308

A `seed` of a module that doesn't exist: a standard module name that
isn't one (the message lists them; `plum stdlib` shows their functions),
or a file that can't be read (`seed ./shapes` looks for `shapes.plum` next
to the importing file).

### E0309

Something in a `match` pattern that can't be one. A pattern is a literal, a
range, a kind case (with names to bind its values), a `root` constant, or
`_`. A bare name doesn't match anything: use `else`. A case may be written
with its kind, `Shape.Circle(r)`; the error names a kind that has no such
case (`Shape has no case 'Square'`).

```plum
match light {
    Red => stop()
    other => go()     # error
    else => go()      # fix
}
```

### E0310

A `tree`, `trait` or `kind` declared inside a function. Declare it at the
top of the file.

### E0311

Modules that import each other in a circle: `a` imports `b`, which
imports `a` (perhaps through others). The message shows the whole circle.
Move what both need into a module of its own that both import.

## Types

### E0401

A value that is computed and then thrown away. A line on its own must do
something: call a function, assign, declare.

```plum
total + 1             # error: the sum goes nowhere
total += 1            # fix
x == 5                # error: did you mean '='?
```

### E0402

A value of the wrong type. The only automatic conversion is int to float;
everything else is written: `int(x)`, `float(x)`, `str(x)`.

```plum
plant count: int = "5"      # error
plant count: int = int("5") # fix
plant n = 5
n /= 2                      # error: '/=' makes a float; use '//='
```

### E0403

An operator used on values it doesn't work on: adding text and a number,
comparing values that are never equal, bitwise operators on floats. On
objects, an operator needs its method in the object's tree (`plus` for
`+`, `compare` for `<`, `raised_to` for `**`, ... spec 8.5), taking the
value on the right. A number beside an object needs the tree's
`from_int` (or `from_float`) unless the method takes the number itself;
a number on the left always does, since `2 * v` isn't turned into
`v * 2`.

```plum
drop("total: " + 5)         # error
drop("total: {5}")          # fix: interpolation
```

```plum
tree Cents {
    n: int
    branch plus(other: Cents) -> Cents => Cents(self.n + other.n)
}
drop(Cents(5) + 1)          # error: plus takes a Cents
drop(Cents(5) + Cents(1))   # fix: make the Cents yourself,
                            # or give Cents from_int(n: int) -> Cents
```

### E0404

A condition that isn't a bool. Plumlang has no "truthiness": write the
comparison you mean.

```plum
if count { }                # error
if count > 0 { }            # fix
```

### E0405

A call of something that isn't a function: a number, a trait, a kind.

### E0406

The wrong number of arguments, or a required argument left out.

```plum
branch add(a: int, b: int) -> int => a + b
add(1)                      # error: missing 'b'
```

### E0407

A named argument the function doesn't have, or an argument given twice.

### E0408

A value that may be `none` used as if it were always there. Give a default
with `??`, call through it with `?.`, or check it with `if plant`.

```plum
plant nickname: str? = ask("Nickname? ")
drop(nickname.upper())              # error
drop(nickname?.upper() ?? "none")   # fix
if plant n = nickname { drop(n) }   # fix
```

A method that changes a list, map or set in place, called through `?.`,
is this error too: `?.` would change a copy (spec 3.3).

Calling a function that may be none, `f(1)` with `f: ((int) -> int)?`,
is the same error: check it with `if plant g = f { g(1) }`.

### E0409

A type the checker can't work out: `none`, `[]`, `{:}`, `set()`, `deque()`,
`heap()` or `counter()` with nothing to say what they hold. Write the
type.

```plum
plant names = []                    # error
plant names: list[str] = []         # fix
```

A lambda's parameter with no type, where nothing around the lambda says
what it takes, is the same error; so is a variable used in a lambda before
its declaration has given it a type, as when the lambda calls itself
(spec 6.4):

```plum
plant inc = (x) => x + 1                     # error
plant inc = (x: int) => x + 1                # fix
plant fact = (n: int) => {
    return if n < 2 { 1 } else { n * fact(n - 1) }
}                                            # error: fact's type isn't known yet
plant fact: (int) -> int = (n) => {
    return if n < 2 { 1 } else { n * fact(n - 1) }
}                                            # fix
```

### E0410

Indexing with the wrong type of index, or indexing something that can't be
indexed. A deque and a heap have no index (read their ends with `first()`,
`last()` and `peek()`, or make a list of them), and a counter's counts are
read with `c[x]` but never assigned: they change through `add` and
`remove`.

```plum
plant words = counter(["a"])
words["a"] = 3                      # error
words.add("a", 2)                   # fix
```

### E0411

A `return` that doesn't fit its function: a value from a function with no
`->` result, or no value from one that has it. In a lambda whose result
comes from its returns (spec 6.4), a `return` without a value beside one
with a value.

### E0412

A `for` loop over something that isn't a range, list, set, map, deque,
heap, counter, string or channel; or two loop names over something other
than a map or a counter.

```plum
for i, x in items { }               # error
for i, x in items.enumerate() { }   # fix
```

### E0413

Throwing or catching something that isn't an error. Errors are trees that
extend `Error` (or one of the built-in error trees).

```plum
throw "failed"                      # error
throw ValueError("failed")          # fix
```

The same holds for `throw` used as a value: `x ?? throw 404` is an error.

### E0414

A type with the wrong number of type arguments: `list` needs one
(`list[int]`), `map` two (`map[str, int]`), `int` none. Also a collection
that can't hold its items: a set or a counter of values that can't be map
keys, or a heap without a key of items it can't order (numbers, strings
and tuples of them are ordered).

```plum
plant jobs = heap[Job]()                        # error: how are Jobs ordered?
plant jobs = heap[Job](key: (j) => j.due)       # fix
```

### E0418

A range (`0..5`) used as a value. A range is written where it is used: in
a `for` loop, a slice, after `in`, as a `match` pattern, or in
`list(...)`, which makes a list of its numbers.

```plum
plant r = 0..5        # error
for i in 0..5 { }     # fix
plant r = list(0..5)  # or: [0, 1, 2, 3, 4]
```

### E0415

A field, method or kind case that doesn't exist. A common case is a
method of a value that is `none` because it came from a method that
changes a list, map or set in place: `reverse`, `sort`, `push`, `clear`
and the like give `none`. Use the copying method instead, or call the
in-place one on its own line.

```plum
drop(word.chars().reverse().join(""))    # error: reverse() gives none
drop(word.chars().reversed().join(""))   # fix: reversed() gives a new list
```

### E0416

A conversion that isn't allowed: `bool(x)` (write the comparison), `as`
between non-numbers (use `int(...)`, `str(...)`), or converting a value
that can't be converted.

### E0417

A `match` pattern that can't match the value: a case of another kind, a
literal of another type, or a case pattern naming the wrong number of
values.

### E0420

A tree names a trait but doesn't have one of the trait's methods (and the
trait gives no default). Add the method with the trait's parameters and
result.

### E0421

A method that overrides a parent's method, or provides a trait's, with
different parameters or a different result. Code that calls it through
the parent or the trait passes what that declaration says, so the types
must be the same.

```plum
tree Animal { branch speak() -> str => "..." }
tree Dog : Animal { branch speak(loud: bool) -> str => "woof" }   # E0421
```

### E0422

A field without a default that nothing sets. A tree with `init` must set
each such field at the start of `init` (`self.name = name`), before
anything else uses `self`; a tree that adds such a field needs its own
`init` if its parent has one.

```plum
tree Point {
    x: float
    y: float
    branch init(r: float) {
        self.x = r
        drop(self)        # E0422: self.y isn't set yet
    }
}
```

### E0423

A field or method whose name starts with `_` used outside its tree's
methods (or those of trees extending it). The underscore makes it private.

A tree's constructor called in another module than the tree's can't fill
its private fields either, by position or by name: they take their
defaults. A private field without a default makes the constructor
unusable there; the tree's module gives it an `init`, or a function that
makes one (spec 8.2).

### E0424

A method the language calls itself, written with the wrong shape:
`to_str() -> str` (for printing), `to_str_precision(precision: int) ->
str` (for `"{x:.2}"`), `equals(other: <this tree>) -> bool`
(for `==`), `compare(other: <this tree>) -> int` (for `<`, `<=`, `>`,
`>=` and sorting), the operator methods `plus`, `minus` (`+`, `-`),
`times`, `divided_by`, `floor_divided_by`, `remainder`, `raised_to`
(`*`, `/`, `//`, `%`, `**`) taking `<this tree>` (all but `plus` and
`minus` may take an `int` or `float` instead) and returning
`<this tree>`, `negate() -> <this tree>` (unary `-`),
`from_int(n: int) -> <this tree>` and `from_float(x: float) -> <this tree>`
(a number beside an object in an operator), and `init(...)` with no
result. `<this tree>` means the tree, a tree it extends or a trait it
has.

```plum
tree Money {
    cents: int
    branch plus(other: int) -> Money => Money(self.cents + other)   # E0424
}
```

Write `plus(other: Money) -> Money`; to add a number with `+`, also
give the tree `from_int(n: int) -> Money`, and `money + 5` is
`money.plus(money.from_int(5))`.

### E0425

`weak` on a field whose type isn't an optional tree or trait. A weak
reference reads as `none` once its object is freed, so its type must be
optional, like `parent: weak Node? = none`; numbers, strings and
collections are values and can't be weak.

### E0426

A tree object given to `spawn`, as an argument or as the object whose
method the task would run (also inside a list or map). Tasks don't share
objects (spec 12.3): give the task the plain values it needs, and send
results back through a `Channel`.

### E0427

A tree or trait that extends itself, directly or through the trees and
traits it extends. Break the circle.

```plum
tree A : B {}         # error: A extends B, which extends A
tree B : A {}
```

### E0428

A tree or trait that extends trees and traits more than 32 deep (counting
itself). Make the hierarchy flatter: hold a value instead of extending its
tree, or merge levels.

### E0429

A tree with more than 255 fields, counting the fields of the trees it
extends. Its constructor would take more arguments than a call can pass;
group related fields into a tree of their own.


### E0430

A negative index written as a number: `xs[-1]`, `text[-1]`, `xs[1..-1]`
or `j.at(-1)`. Indexes count from 0 and are never negative (spec 3.4), so
this can never give an item.

```plum
drop(xs[-1])                  # error
drop(xs.last() ?? 0)          # fix: the last item, none if xs is empty
drop(text[len(text) - 1])     # the last character of a str
```

### E0431

A range's step in the wrong place, or a step of 0. A step goes with the
range of a `for` loop or of `list(...)`, and a step of 0 would never get
anywhere (spec 4.11). A step in a slice, after `in` or in a pattern isn't
allowed.

```plum
for i in 0..10 step 0 { }         # error
for i in 0..10 step 2 { }         # fix
drop(xs[0..10 step 2])            # error
drop(list(0..10 step 2).map((i) => xs[i]))  # fix
```

### E0432

A tuple taken apart into the wrong names, or a numbered item that isn't
there. `plant (a, b) = value` and `for (k, v) in items` need a tuple with
as many items as there are names (use `_` for an item you don't need),
and `t.0`, `t.1` work only on a tuple, up to its last item.

```plum
plant (q, r) = divmod(17, 5, 1)   # error if it gives 3 items
plant (q, r, _) = divmod3(17, 5)  # fix: '_' for the third
drop(pair.2)                      # error: a pair has items 0 and 1
drop(xs.0)                        # error: a list is indexed, xs[0]
```

### E0433

A name that isn't a value, used as one: a type, a tree, a trait, a kind, a
module, or a built-in function. A type or tree is called to make a value;
a built-in function is wrapped in a lambda that calls it.

```plum
plant t = int                          # error: 'int' is a type
plant ch = Channel[int]                # error
plant ch = Channel[int]()              # fix
plant size = len                       # error
plant size = (s: str) => len(s)        # fix
```

### E0434

An `is` test that gives the same answer every time (spec 4.9). On an
optional `T?`, `is` asks `is none` or `is T`; on a trait or tree value, it
asks about the object's tree. A value that is never none can't be `none`,
and an `int` is always an `int`.

```plum
plant n: int? = find(xs)
if n is str { }        # error: an int? never holds a str
if n is int { }        # fix: n holds a value
plant k = 3
if k is none { }       # error: k is an int, never none
```

## Control flow

### E0501

A function with a result (`-> type`) that can finish without returning
one. Every path must end in `return` (or `throw`).

```plum
branch sign(n: int) -> str {
    if n > 0 { return "positive" }
    if n < 0 { return "negative" }
}                     # error: no return when n is 0
```

Add `return "zero"` at the end, or make the last `if` an `if ... else`.
The same holds for a lambda with a block body whose result isn't `none`,
whether its context or its returns give that result (spec 6.4).

### E0502

`break` or `continue` outside a loop. A lambda is a new function, so a
`break` inside one doesn't reach a loop around it.

### E0503

A `match` that doesn't cover every possible value (spec 5.3): a kind case
left out, a bool match without both `good` and `bad`, a match on a tuple
that leaves out a combination of its bools and kind cases (the message
shows one, like `(good, bad)`), or a match on a number or string without
an `else` arm.

```plum
kind Light { Red, Yellow, Green }
match light {
    Red => stop()
    Green => go()
}                     # error: doesn't cover 'Yellow'
```

## Warnings

### W0201

A doc comment (`##` lines, spec 2.2) that documents nothing, reported by
`plum doc`: doc comments document the declaration on the line right
after them, so a blank line between the two, a `plant` or `seed` below
them, or the end of the file leaves them documenting nothing. `##` lines
inside a function's body are ordinary comments and aren't reported.

```plum
## The area of a circle.          # warning: the blank line cuts it off

branch area(r: float) -> float => 3.14159 * r ** 2

## The area of a circle.          # fix: right above the declaration
branch circle_area(r: float) -> float => 3.14159 * r ** 2
```

### W0202

A code block in a doc comment that is never closed, reported by
`plum doc`: the rest of the doc comment would be code. End it with a
`##` line of three backticks.

### W0401

`drop` is given a call that gives no value, so it prints `none`: a
function without a result, or a method that changes a collection in
place.

```plum
drop(xs.sort())        # warning: prints none
xs.sort()              # fix: sort, then print the list
drop(xs)
drop(xs.sorted())      # or print a sorted copy
```

### W0402

A `for` loop or `list(...)` over a range whose ends (and step) are numbers
and that holds no number, so the loop never runs. A range counts up unless
its step is negative (spec 4.11).

```plum
for n in 99..0 { }                # warning: never runs
for n in 99..0 step -1 { }        # fix: 99 down to 1
for n in 99..=0 step -1 { }       # or 99 down to 0
```

### W0403

A function changes a list, map or set parameter in place and never reads
it otherwise. Parameters are values (spec 6.3): the function changes its
own copy, the caller's list stays as it was, and the change is lost.

```plum
branch add_one(xs: list[int]) {
    xs.push(1)                        # warning: the caller's list is unchanged
}

branch add_one(xs: list[int]) -> list[int] {
    xs.push(1)                        # fix: return the changed copy
    return xs
}
```

### W0404

A `Json` compared with `none`, or matched against a `none` pattern. A
JSON null is a value of its own, not `none` (since 2.5), and a `Json` is
never `none`, so `j == none` is always `bad`, `j != none` always `good`,
and a `none =>` arm of a `match` on a `Json` never matches. Test for
JSON's `null` with `is_null()`. A `Json?` (from `try`, say) can still be
`none`, and comparing or matching it with `none` is fine.

```plum
plant doc = json.parse(text)
if doc == none { }         # warning: always bad
if doc.is_null() { }       # fix: the document is null
match doc {
    none => drop("null")   # warning: never matches
    _ => drop(doc)
}
```

### W0501

Code after a `return`, `throw`, `break` or `continue` that can never run,
or after a statement whose value has the type never (spec 10.2), like
`exit(1)` or `plant x = throw E()`.

### W0502

A local variable that is declared but never used. Remove it, or start its
name with `_` to say it is unused on purpose. A module's own variables and
`root` constants (at the top of a file) aren't reported: other modules may
import them, and a leading `_` would make them private (spec 9).

## Compiling

### E0601

A feature the compiler can't turn into bytecode yet. The program is
correct (`plum check` accepts it), but it can't run until the feature is
built; the roadmap is issue #36. Today that is mostly using a method or
a kind case as a value: wrap it in a lambda, like
`plant f = (s: str) => s.upper()`. A standard module's function is a value
like any other (`plant f = math.sqrt`, `clock: () -> float = time.clock`).

### E0602

A limit of the bytecode format: a function with more than 65,535 constants
or local variables, or a block or loop too long to jump over. Split the
function into smaller ones.

### E0603

A value whose type the checker didn't work out, reaching an instruction
made for one type (`+`, `<`, `-x`). The bytecode's typed instructions
trust their operands' types, so the compiler stops instead of guessing.
This is a bug in Plumlang, not in the program: please report it with the
program that shows it.

## Workers and frozen values (planned for 3.0)

These codes are reserved for workers, the isolates that let a program use
every core (spec 12.5 to 12.11). Nothing reports them yet.

### E0701 (planned)

A value that can't leave its isolate is given to a worker: captured by the
function given to `workers.start`, held by a channel that function
captures, or in the worker's result type. Tree objects, functions, tasks
and workers stay in the isolate that made them (spec 12.6); sockets move
instead (E0707). Give the worker values, or `freeze` the object first.

```plum
plant acct = Account("Ada")
workers.start(() => report(acct))              # error: acct is an object
workers.start(() => report_balance(acct.balance))  # fix: give it the value
```

### E0702 (planned)

`workers.start` (or `http.serve`) given something other than the name of
a top-level function or a lambda written in the call, or a function that
takes parameters. The checker must see the function to know what it
captures.

```plum
plant job = () => crunch(rows)
workers.start(job)                       # error: a variable
workers.start(() => crunch(rows))        # fix
```

### E0703 (planned)

Code that runs in a worker uses a module variable (`plant`) of the
program's main file, or a `root` there that holds an unfrozen object.
Those live in the main isolate; a worker has its own memory and doesn't
run the main file's top-level code (spec 12.5). Pass the value in, or
make it a `root`.

```plum
plant limit = 10
branch work() -> int => limit * 2        # error when work runs in a worker
workers.start(work)

root LIMIT = 10
branch work() -> int => LIMIT * 2        # fix
```

### E0704

The lambda of `spawn (() => ...)()` assigns to a local variable it
captured, or changes an item of one (`xs[0] = 1`). The task got its own
copy of that variable when it was spawned (spec 12.3), so the change would
never reach the code that spawned it. Return the result and get it with
`wait()`, or send it on a channel. Module variables aren't captured, and
assigning a field changes an object, which the task shares; neither is
this error.

```plum
branch count_words(lines: list[str]) -> int {
    plant total = 0
    spawn (() => {
        total = len(lines)                      # error
    })()
    plant job = spawn (() => len(lines))()      # fix
    return job.wait()
}
```

The function given to `workers.start` (planned for 3.0, spec 12.5.1) will
follow the same rule, for the same reason: the worker gets a copy of what
it captures.

### E0705 (planned)

`freeze` given something that can't be frozen: a function, a task, a
worker, a channel, a socket or file, or an object of a tree with a `weak`
field (anywhere inside it). Frozen values never change and can be read by
every isolate at once (spec 12.7); these things change by their nature.

```plum
freeze(node)            # error: Node has a weak field, parent
freeze(node.name)       # fine: a str
```

### E0706 (planned)

A change to a frozen object (a `Frozen[T]`): assigning one of its fields,
or calling a method that assigns one, directly or through another method
(spec 12.7). Make a new object with the change instead.

```plum
plant config = freeze(Config("localhost", 8080))
config.port = 9090                               # error
plant moved = freeze(Config(config.host, 9090))  # fix
```

### E0707 (planned)

A variable is used after the handle it holds (a `Connection`, `Listener`
or `UdpSocket`) moved to another isolate: sent on a channel, captured by
the function given to `workers.start`, or returned from a worker. A
handle can't be copied, so the isolate that receives it owns it and the
sender can't use it again (spec 12.6.3). Finish with the handle before it
moves, or let the receiver do the rest.

```plum
plant conn = server.accept()
conns.send(conn)
drop(conn.remote())                  # error: conn has moved

plant conn = server.accept()
drop(conn.remote())                  # fix: use it first
conns.send(conn)
```

## Foreign functions

Foreign functions call C code in a shared library (spec 15,
[ffi.md](ffi.md)). They are unsafe: Plumlang can't check what the C code
does, so a program runs them only with `plum run --allow-ffi`. These are
the mistakes in declaring them.

### E0801

A `foreign` block that isn't at the top level of a file. Foreign functions
are module functions: declare them outside every function and block, and
call them from anywhere.

```plum
branch setup() {
    foreign "libm.so.6" {             # error
        branch cos(x: float) -> float
    }
}

foreign "libm.so.6" {                 # fix: at the top level
    branch cos(x: float) -> float
}
```

### E0802

A `foreign` block written the wrong way. After `foreign` come the names of
the libraries to try, as plain strings (not empty, without `{...}` in
them), separated by commas; then, in `{ }`, one or more functions written
like `branch name(x: int) -> int`, without a body: the body is the C
function of the same name.

```plum
foreign "libm.so.6" {
    branch cos(x: float) -> float { return x }   # error: a body
}

foreign "libm.so.6", "libm.dylib", "msvcrt" {
    branch cos(x: float) -> float                # fix
}
```

### E0803

A type C can't take or give. A foreign function's parameters are `int` (a
C `int64_t`), `float` (`double`), `bool`, `str` or `str?` (a
`const char *`, with `none` for `NULL`), and `Pointer` or `Pointer?` (an
address C gave, such as a handle on an object of the library's). Its
result is one of those or nothing (`void`). Lists, maps, trees and
functions don't cross into C: pass their parts.

```plum
foreign "./geometry" {
    branch area(sides: list[float]) -> float           # error
    branch area(width: float, height: float) -> float  # fix
}
```

### E0804

A foreign function's parameters break its rules: it has more than 4, or
one has a default value. C gets every argument from the call, so write a
Plumlang function around the foreign one to fill in defaults.

```plum
foreign "./draw" {
    branch line(x1: int, y1: int, x2: int, y2: int, width: int) -> int  # error: 5
}
```

## Packages

Errors in `plum.toml` and `plum.lock` are shown like compile errors, at
their line and column. They stop `plum run` of a package directory, every
`seed` of a package, and the package commands. See
[orchard.md](orchard.md).

### E0901

`plum.toml` or `plum.lock` isn't in the TOML that Plumlang reads: a small,
strict part of TOML with `[tables]`, `key = "strings"`, `'literal
strings'`, lists of strings and `#` comments. Numbers, booleans, inline
tables, `[[arrays of tables]]`, dotted keys and multi-line strings are
not accepted; write every value as a string.

```toml
version = 1.0       # error
version = "1.0.0"   # fix
```

### E0902

A key set twice in one table, a `[table]` declared twice, or a name used
both as a key and as a table. Keep one.

### E0903

A table or key `plum.toml` doesn't have, usually a misspelling. The
tables are `[package]`, `[dependencies]` and `[registries.NAME]`; the keys
of `[package]` are `name`, `version`, `entry`, `lib`, `description`,
`license`, `authors`, `repository`, `keywords` and `plum`, and those of a
registry are `url` and `packages`. A registry is a table of its own,
`[registries.acme]`, not a key of `[registries]`.

### E0904

A field that is missing or of the wrong shape: `[package]` needs `name`,
`version` and `entry`; `authors` and `keywords` are lists of strings, the
others strings. A description has at most 300 bytes, and a package at
most 10 keywords of 1 to 30 lowercase letters, digits and `-`. A
registry's `url` starts with `https://`, `http://` or `file://` and holds
no user name or password (a token goes in the environment), and its
`packages` is a list of names.

### E0905

A package name that can't be used, as the package's own name or a
dependency's: a name has 2 to 40 lowercase letters, digits and single
`-`, starts with a letter, and doesn't end with `-`. It can't be a
standard module's name (`json`, `net`, `hash`...), `plum`, `std`,
`stdlib` or `orchard`, or a keyword once its `-` become `_`. A package
can't depend on itself. A registry's name, `[registries.NAME]`, has the
same letters, and isn't `orchard`, the name of the default registry.

### E0906

A version that isn't three numbers, `MAJOR.MINOR.PATCH`, like `"1.4.0"`.
Numbers have no leading zeros; pre-release labels (`1.0.0-beta`) aren't
supported.

### E0907

A version range that isn't one of `^1.2` (compatible: the same left-most
non-zero number), `~1.2.3` (the same minor version), `=1.2.3` (exactly),
`>=1.2` (at least), `>1.2` (above), `<2` (below), `<=1.2` (at most) or
`*` (any), or several of those with commas between (`">=1.2, <1.5"`)
that some version meets. A bare version, `"1.2"`, means `^1.2`.

### E0908

A `seed` of a package the module's `plum.toml` doesn't list in
`[dependencies]`. Standard modules come first; any other name is a
package, and only declared ones can be seeded. Add it with `plum add
NAME`. Inside an installed package, the package's own `plum.toml` must
list it. (A file with no `plum.toml` above it gets E0308 instead.) In
`plum remove`, the package isn't a dependency.

```plum
seed weather      # error: run `plum add weather` first
```

### E0909

A `seed` of a declared package that isn't installed: there is no
`plum.lock`, the lock doesn't list it, or the cache doesn't hold the
version it names (or holds a damaged copy, or a different bundle of the
same name and version: another project's, from another registry). Run
`plum install`.

### E0910

A `plum.lock` that `plum` didn't write: every table is
`[packages.NAME]` with a `version`, a `source` (`"orchard"` or a
registry's name), a `sha256` of 64 lowercase hex digits, and
`dependencies`, a list of names. Delete it and run `plum install` to
write it again.

### E0911

An `entry` or `lib` that doesn't name a `.plum` file inside the package:
a relative path with `/` between its parts, without `..`, a drive letter
or a part starting with `.`.

### E0920

`plum install` or `plum add` downloaded a bundle whose sha256 isn't the
one `plum.lock` (or the index) records. Nothing is unpacked. The bundle
changed after it was locked, or the download was tampered with. Every
bundle is checked before any is unpacked, so a mismatch changes nothing:
not the cache, `plum.toml` or `plum.lock`. If the package was
legitimately republished, run `plum update NAME`.

### E0921

A bundle holds a path that could write outside its package: `..`, an
absolute path, a drive letter, a backslash, a part starting with `.`, a
device name like `NUL`, a file a package doesn't hold, or two names that
differ only in case. The whole bundle is refused before anything is
written. Report the package to the registry.

### E0922

No version of a package satisfies every requirement. The message lists
each requirement with the chain of packages that leads to it, from the
project down, and says when a yanked version would have fit:

```text
plum: error[E0922]: version conflict for 'colors'; no version satisfies them all:
  app -> frame 1.0.0 -> easel 2.0.0 requires colors ^2.0
  app -> paint 1.0.0 requires colors ^1.0
```

Change a range so they overlap. When the resolver tried every version
and still found no set that fits, it names the last conflict it met.

### E0923

Orchard has no such package or bundle, `PLUM_ORCHARD` isn't an
`https://`, `http://` or `file://` URL, or the server answered with an
error. `plum search` finds the right name.

### E0924

A file from Orchard isn't what it should be: an index or `search.json`
that isn't valid, or a bundle that isn't JSON, is over 1 MB, has a format
this `plum` doesn't know, holds non-text files, or holds another
package's `plum.toml`.

### E0925

`plum package` (or `plum publish`) refused the package: a file of it has
compile errors (`plum check` runs on every `.plum` file), isn't UTF-8
text, has a name a package can't hold, the bundle is over 1 MB, `entry`
or `lib` isn't among its files, or (to publish) `repository` isn't a
`https://github.com/OWNER/REPO` URL.


### E0926

`plum new NAME` can't make the project: NAME isn't a valid package name
(2 to 40 lowercase letters, digits and single `-`, starting with a letter;
not a standard module's name or a keyword), or a file or directory called
NAME already exists in the current directory. Nothing is written.

### E0927

A package needs another `plum`: every version that fits the ranges asks,
with `plum = ">=2.6"` in its `plum.toml`, for a `plum` this one isn't, or
`plum.lock` holds such a version (locked by someone with a newer `plum`).
Upgrade `plum`, require an older version of the package, or run
`plum update NAME` to choose one that works with this `plum`.

### E0928

A registry can't be used: plum.toml's `[registries.NAME]` has no `url`
and `PLUM_REGISTRY_NAME_URL` isn't set, `plum.lock` names a registry
plum.toml doesn't have, the registry answered 401 or 403 (set its token,
`PLUM_REGISTRY_NAME_TOKEN` or `PLUM_ORCHARD_TOKEN`, or check it), or a
token would go over plain `http://` to another machine, which `plum`
refuses. See [orchard.md](orchard.md#private-registries).

### E0929

`plum install --locked` can't install exactly what `plum.lock` lists:
there is no `plum.lock`, or it no longer matches `plum.toml` (a
dependency added, removed or with a range the locked version is outside,
or a package moved to another registry). The message says which. Run
`plum install` without `--locked`, and commit the new `plum.lock`.