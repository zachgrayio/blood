# Blood REPL

Run `blood repl` to start an independent, in-memory session. It does not load a
project or require a store. Combine expressions, `let` bindings and function, struct or enum definitions
in one cell. Separate them with semicolons at the prompt, or with newlines
in the session API. The prompt continues on the next line while a delimiter
is open. Input can also come from a pipe.

~~~text
blood> let numbers = [10u64, 20u64, 30u64]; fn double(x: u64) -> u64 { x * 2 }; let result = double(numbers[1])
40
blood> numbers[1] = 99
()
blood> result + 2
42
blood> :bindings
numbers: [u64; 3]
result: u64
~~~

Use `:bindings` to list variables and types, `:reset` to clear the session, and
`:quit` or EOF to exit. Names are unique across declarations and bindings;
assign a new value of the same type instead of repeating a binding
(function-valued `fn(...)` bindings are read-only and cannot be reassigned in
place). An isolated integer defaults to `u64`. Annotate ambiguous expressions,
for example `let items: [u64; 2] = [1, 2]`.

Ordinary strings interpolate values: `let n = 42; "answer: $n"` displays
`answer: 42`. Use `r#"..."#` for literal `$` and backslashes. If the text
contains `"#`, use `r##"..."##` instead.

Generic functions specialize on use. Give a stored function a concrete type:

~~~text
blood> fn id<T>(move x: T) -> T { x }
id
blood> let n = 40
40
blood> let add: fn(u64) -> u64 = |x| x + n
<closure>
blood> n = 0
()
blood> add(id(2u64))
42
~~~

Stored captures are a **VM session extension**. Native Blood does not accept
capturing function pointers. Each closure has its own snapshot of the values
it reads, not a loan of the original variables. Captures can be strings or
plain, implicitly copyable data such as integers and arrays of integers. A
mutable capture, borrowed view or buffer is not a valid snapshot.

## Project and standard-library imports

Start `blood repl --project` in a Blood project. The compiler resolves the
checkout and standard library as for a check. This reads project files and
uses a temporary store; it does not grant guest file or process access.
Use `:import` with one public name from `blood map`. Import each method you want
to call, including the methods used with dot syntax.

~~~text
blood> :import std.text.split
std.text.split
blood> let words = std.text.split("red blue", " ")
{ [red, blue] }
blood> :import std.Vec.push
std.Vec.push
blood> words.push("green")
()
blood> :import std.text.join
std.text.join
blood> std.text.join(words, ",")
red,blue,green
~~~

The same command imports project functions, types and constants. Private
helpers stay private. For generic bounds, explicitly import the implementations
for your argument types. For example, run the following in a fresh project
session:

~~~text
:import std.Eq_for_str
:import std.Hash_for_str
:import std.Map.new
:import std.Map.insert
:import std.Map.get_cloned
let m = std.Map.new<str, u64>()
m.insert("answer", 42u64)
m.get_cloned("answer")
~~~

The last cell prints `Some { 42 }`. Imports are more expensive than subsequent
evaluations. The project snapshot stays fixed: `:reset` drops the imported
names and values, but does not reload edited files. Restart to pick up edits.

## State and effects

The whole cell is parsed before execution. Statements run in order and share
one VM budget. The last result is displayed. A failed check, VM trap or
exhausted budget leaves all declarations and bindings unchanged.
Previously submitted cells are **never executed again**. A side effect that
happened before a trap is **not** undone.

File and process operations are absent by default. The following flags grant
access for the whole session, including after `:reset`. Only use them with
trusted input. The REPL is not a sandbox.

- `blood repl --allow-read` provides `read(path)`, returning UTF-8 file contents.
- `blood repl --allow-run` provides `run(command)`, returning the successful
  process's stdout. Words split on spaces, with no shell quoting or expansion.
  The process runs with your permissions; this can also read or change files.

These are synchronous calls from guest code. For example,
`if false { read("missing") } else { "ok" }` does not open a file. An I/O error
stops the cell. Interpreter step limits do not time out host operations.

## Compiler API

Code in the compiler package can embed the session directly:

~~~blood
let session = blood.repl.Session.new()?
let _ = session.eval("let n = 6")?
let result = session.eval("n * 7")?
~~~

`eval` returns display text or raises `blood.repl.Error`. `variables()` returns
names and types without evaluating anything. To supply a callback, implement
`blood.eval.TextHost`, register its name with `session.bind_host(name)?` and pass
the host to `session.eval_with(source, mut host)?`. The VM validates the
signature and dispatches by linked function identity. The default `call` takes
one `str` and returns `str`. Register `.Measure` for `measure` (two `str` to
`u64`) or `.Edit` for `edit` (three `str` to `str`). These optional methods
refuse calls unless implemented. Arguments are borrowed separately. Merely
declaring a function with a matching name cannot install a host operation.
The ordinary compiler and test interpreter do not install callbacks.

For imports, pass a prepared checkout and matching query request to
`blood.repl.Project.open`. Use `session.import_name(mut project, name)?`, then
`project.close()` when finished importing. The query session reuses checked
answers across imports. Evaluations do not consult the store, even for later
specializations of an imported generic.

## Session lifetime

The session retains signatures, ownership summaries, generic graphs, baked
constants and lowered units. It checks each expression in a new function
with the live variables as parameters. Type inference can check a local
binding first; that probe is never run. The linker follows references from
the new unit and saved function values, not the entire project or native
runtime. The VM caches the non-entry bytecode for the last matching linked
layout and function bodies. Entry code and execution results are never reused.

Each run uses a private working heap. After success the session publishes the
new values and mutations, copying only reachable data and relocating saved
functions by identity. A transient callback does not become a declaration.

## Current limits

- Without `--project` the prelude includes built-in string and buffer
  operations and interpolation for `str`, `bool` and `u64`. Project mode loads the real library, not a native runtime.
  Not all library code can run in the VM. Native FFI, arbitrary host services
  and automatic discovery of trait implementations are not provided.
- Submit `:import` on its own. Functions can call previous
  functions and recurse. Pass session variables to named functions explicitly.
  There is no project write-back or declaration redefinition.
- Session values must have a nameable, owned representation. Escaping
  borrowed views, stack callbacks and raw pointers are not supported.
- Costs grow with the size of the live data and reachable definitions. No
  native compiler or linker runs per cell.
