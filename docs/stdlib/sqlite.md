# sqlite

An SQL database in a file or in memory, with [SQLite](https://sqlite.org)
built into `plum`: no server, no library to install.

```plum
seed sqlite

plant db = sqlite.open("shop.db")
db.execute_script("""
    CREATE TABLE IF NOT EXISTS items (
        id INTEGER PRIMARY KEY,
        name TEXT NOT NULL UNIQUE,
        price REAL NOT NULL
    );
    """)

db.execute("INSERT INTO items (name, price) VALUES (?, ?)", ["pear", 1.25])
drop(db.last_insert_id())

for row in db.query("SELECT name, price FROM items WHERE price < ?", [2.0]) {
    drop("{row["name"]}: {row["price"]}")
}
drop(db.query_value("SELECT count(*) FROM items"))
db.close()
```

`sqlite.open(":memory:")` is a new, empty database in memory, gone when
it is closed.

## Parameters, never pasted SQL

Values go into SQL only as **parameters**: a `?` in the SQL and a list of
values, or a `:name` (also `@name`, `$name`) and a map from names to
values:

```plum
db.execute("UPDATE items SET price = ? WHERE name = ?", [1.5, "pear"])
db.query("SELECT * FROM items WHERE name = :name", {"name": name})
```

SQLite reads the SQL first and only then gets the values, so a value is
always just a value: `Robert'); DROP TABLE items;--` is a name like any
other. Don't build SQL out of input with `+` or `"{...}"`. A parameter can
stand for a value, not for a table or column name; choose those from a
fixed list in your own code.

The number of values must match the parameters, a map must have a value
for every name and no name the SQL doesn't use (nor a name with a zero
byte); anything else is a `ValueError` before the statement runs. One
key gives every parameter with its name, so `:a` and `$a` both take
`"a"`. A list gives named parameters too, by position; a map can't give
`?` parameters, which have no name. `execute`, `query` and `prepare`
take one statement: SQL with a second one after it is a `ValueError`, so
input can't add a statement either. `execute_script` runs several (a
schema, say) and takes no parameters.

## Values

| SQLite | Plumlang |
|---|---|
| `NULL` | JSON null (`is_null()` is `good`) |
| `INTEGER` | `int` (64-bit) |
| `REAL` | `float` |
| `TEXT` | `str` |
| `BLOB` | `str` (its bytes) |

A parameter may be an `int`, `float`, `str`, `bool` (stored as 1 or 0),
`none` or a JSON null (both stored as `NULL`); a `str` is stored as `TEXT`, whatever bytes it holds, and comes
back unchanged.

A row is a `map[str, Json]` from column name to value, the columns in
their order: take values out with the [`Json` methods](json.value.md),
`row["price"].float() ?? 0.0`. Two columns with the same name keep the
last one, so name them with `AS`. A `NULL` is a JSON null, as in
[`json`](json.md): `row["price"].is_null()`. `query_value` gives the
first column of the first row, or `none` when there is no row; a `NULL`
value is a JSON null, so the two can be told apart.

## Transactions

`transaction` runs a function in a transaction: committed when it
returns, rolled back when it throws, and the error goes on. Its result
reaches the code around through a captured variable:

```plum
plant moved = 0
db.transaction(() => {
    db.execute("UPDATE accounts SET balance = balance - ? WHERE name = ?", [10, "ada"])
    db.execute("UPDATE accounts SET balance = balance + ? WHERE name = ?", [10, "bob"])
    moved = 10
})
```

A `transaction` inside another (or inside `begin()`) is a savepoint: if
it throws, only its own changes are undone. `begin()`, `commit()` and
`rollback()` do the same by hand; `begin(immediate: good)` takes the
write lock at once instead of at the first write. Many inserts are much
faster in one transaction than each on its own.

Tasks can share a connection (a `plant db` at the top of the program,
say), but a transaction belongs to the task that opened it. While it is
open, SQL from any other task on that connection waits for it to end,
the other tasks running meanwhile, so another task's statements never
join it and are never undone by its rollback. A `transaction` in another
task is a transaction of its own, not a savepoint of this one. The wait
lasts at most the connection's `timeout`, then it is an `SqlError`
(`BUSY`); a task that waits for another task while holding a transaction
that task needs gets that error rather than waiting forever.
`in_transaction()` is about the connection, any task's transaction.

## Prepared statements

`prepare` reads the SQL once; the `Statement` then runs with different
parameters as often as needed:

```plum
plant insert = db.prepare("INSERT INTO items (name, price) VALUES (?, ?)")
db.transaction(() => {
    for item in items {
        insert.execute([item.name, item.price])
    }
})
insert.close()
```

Close a statement when it is done with; closing the database closes its
statements too, and using either afterwards is a `ValueError`. A
database left open is closed when the program ends.

## Errors

- `sqlite.SqlError`, an `Error` with a `code`: SQL SQLite can't read
  (`near "FORM": syntax error (at byte 9 of the SQL)`), a table or column
  that isn't there, a failed constraint, a database that is busy,
  read-only, not a database, or can't be opened. `code` is SQLite's
  [extended result code](https://sqlite.org/rescode.html); `primary()` its
  primary code. The module has constants for the common ones: `BUSY`,
  `LOCKED`, `READONLY`, `CANTOPEN`, `CONSTRAINT`, `CONSTRAINT_UNIQUE`,
  `CONSTRAINT_NOTNULL`, `CONSTRAINT_FOREIGNKEY`, `CONSTRAINT_CHECK`,
  `CONSTRAINT_PRIMARYKEY`, `NOTADB` and more (see the reference).

  ```plum
  try {
      db.execute("INSERT INTO users (email) VALUES (?)", [email])
  } catch e: sqlite.SqlError {
      if e.code == sqlite.CONSTRAINT_UNIQUE {
          drop("{email} is taken")
      } else {
          throw e
      }
  }
  ```
- `ValueError`: parameters that don't match the SQL, a parameter that is
  a list, map or other value SQLite can't store, SQL with no statement or
  with more than one, a zero byte in the SQL or the path, an empty path, a
  timeout outside 0 to 86400 seconds, and a closed database or statement.
- `Error`: SQLite isn't built into this `plum` (see below).

## How SQLite is set up

SQLite is built with loadable extensions left out, double-quoted strings
off (`"name"` is always a column, never text), foreign keys enforced
(`REFERENCES` checks by default; `PRAGMA foreign_keys = OFF` turns that
off for a connection), and the math functions (`sqrt`, `pow`, `ln`...) and
JSON functions (`json_extract`...) in. Each connection is in defensive
mode, so SQL can't corrupt the database file by writing to its schema by
hand, and a database file's own triggers and views can't call functions
with side effects. A path is always a file name, never a `file:` URI.

A statement waits up to `timeout` seconds (5 by default) for a lock
another connection holds, then throws an `SqlError` with the code `BUSY`.
The wait, like the statement itself, holds up the task that runs it and
the others of its isolate; a long query in a server is best in a worker
(spec 12.5). A database is used by the isolate that opened it.

`plum` is built with SQLite 3.55.0; `sqlite.version()` says which.
Sandboxed runs refuse `sqlite.open`, as they refuse files.

## Without SQLite

The browser build (the playground) has no SQLite: it would add several
hundred KB to `plum.wasm`, and the browser has no files for it to keep. `make
SQLITE=0` (CMake: `-DPLUM_SQLITE=OFF`) builds a native `plum` without it,
which is about 850 KB smaller. There, the module is still there and
programs using it still compile, but `sqlite.available()` is `bad` and
`sqlite.open` throws an `Error`:

```plum
if not sqlite.available() {
    exit(2)
}
```

## Reference

<!-- reference:begin -->
| Name | Signature | What it does |
|---|---|---|
| `ERROR` | `ERROR: int` | SQL that can't run: a syntax error, a missing table or column |
| `PERM` | `PERM: int` | the operating system refused access to the file |
| `ABORT` | `ABORT: int` | the statement was stopped |
| `BUSY` | `BUSY: int` | another connection holds a lock, past the timeout |
| `LOCKED` | `LOCKED: int` | A lock held by the same connection |
| `READONLY` | `READONLY: int` | A write to a database opened read-only, or a file that can't be written |
| `IOERR` | `IOERR: int` | the operating system failed to read or write the file |
| `CORRUPT` | `CORRUPT: int` | the database file is damaged |
| `FULL` | `FULL: int` | the disk is full |
| `CANTOPEN` | `CANTOPEN: int` | the file can't be opened (or made) |
| `CONSTRAINT` | `CONSTRAINT: int` | A constraint failed (the primary code of the CONSTRAINT_ codes) |
| `MISMATCH` | `MISMATCH: int` | A value of the wrong type for a strict table or an integer primary key |
| `RANGE` | `RANGE: int` | A parameter number out of range |
| `NOTADB` | `NOTADB: int` | the file isn't a database |
| `CONSTRAINT_CHECK` | `CONSTRAINT_CHECK: int` | A CHECK constraint failed |
| `CONSTRAINT_FOREIGNKEY` | `CONSTRAINT_FOREIGNKEY: int` | A FOREIGN KEY constraint failed |
| `CONSTRAINT_NOTNULL` | `CONSTRAINT_NOTNULL: int` | A NOT NULL constraint failed |
| `CONSTRAINT_PRIMARYKEY` | `CONSTRAINT_PRIMARYKEY: int` | A PRIMARY KEY was repeated |
| `CONSTRAINT_UNIQUE` | `CONSTRAINT_UNIQUE: int` | A UNIQUE constraint failed |
| `SqlError` | `tree SqlError` | an error SQLite reported: SQL it can't read, a constraint that failed, a database that is busy, read-only or can't be opened |
| `SqlError.code` | `SqlError.code: int` |  |
| `SqlError.primary` | `SqlError.primary() -> int` | the primary result code, the low byte of `code` (CONSTRAINT for CONSTRAINT_UNIQUE) |
| `Statement` | `tree Statement` | A statement prepared once, to run many times with different parameters (Database.prepare) |
| `Statement.sql` | `Statement.sql: str` |  |
| `Statement.execute` | `Statement.execute(params: Json = []) -> int` | run it with `params`: the number of rows it inserted, changed or deleted |
| `Statement.query` | `Statement.query(params: Json = []) -> list[map[str, Json]]` | run it with `params` and give every row, each a map from column name to value |
| `Statement.query_one` | `Statement.query_one(params: Json = []) -> map[str, Json]?` | the first row it gives, or none if it gives none |
| `Statement.query_value` | `Statement.query_value(params: Json = []) -> Json?` | the first column of the first row (a JSON null for NULL), or none if there is no row |
| `Statement.columns` | `Statement.columns() -> list[str]` | the names of the columns its rows have |
| `Statement.close` | `Statement.close()` | free it; using it afterwards is a ValueError |
| `Database` | `tree Database` | an open database (sqlite.open) |
| `Database.path` | `Database.path: str` |  |
| `Database.execute` | `Database.execute(sql: str, params: Json = []) -> int` | run one statement with `params` (a list for ?, a map for :name): the number of rows it inserted, changed or deleted |
| `Database.execute_script` | `Database.execute_script(sql: str)` | run several statements separated by `;`, without parameters: a schema, say |
| `Database.query` | `Database.query(sql: str, params: Json = []) -> list[map[str, Json]]` | run one statement with `params` and give every row, each a map from column name to value |
| `Database.query_one` | `Database.query_one(sql: str, params: Json = []) -> map[str, Json]?` | the first row of a query, or none if it gives none |
| `Database.query_value` | `Database.query_value(sql: str, params: Json = []) -> Json?` | the first column of the first row of a query (a JSON null for NULL), or none if there is no row: `db.query_value("SELECT count(*) FROM t")` |
| `Database.prepare` | `Database.prepare(sql: str) -> Statement` | prepare one statement to run many times |
| `Database.last_insert_id` | `Database.last_insert_id() -> int` | the rowid of the row the last INSERT added |
| `Database.in_transaction` | `Database.in_transaction() -> bool` | is a transaction open? (Any task's: tasks share the connection.) |
| `Database.begin` | `Database.begin(immediate: bool = bad)` | start a transaction; with `immediate`, take the write lock now rather than at the first write |
| `Database.commit` | `Database.commit()` | make the open transaction's changes permanent |
| `Database.rollback` | `Database.rollback()` | undo the open transaction's changes |
| `Database.transaction` | `Database.transaction(body: () -> none, immediate: bool = bad)` | run `body` in a transaction: committed if it returns, rolled back if it throws (and the error thrown on) |
| `Database.close` | `Database.close()` | close it, and every statement prepared on it |
| `open` | `open(path: str, readonly: bool = bad, create: bool = good, timeout: float = 5.0) -> Database` | open the database in the file at `path`, made if it isn't there (unless `create` is bad); ":memory:" is a new database in memory |
| `available` | `available() -> bool` | is SQLite built into this plum? (Not in the browser build, nor one made with `make SQLITE=0`.) |
| `version` | `version() -> str` | the version of SQLite built in, like "3.55.0"; "" without it |
<!-- reference:end -->
