# Generated overlap conformance check

`gen.ts` writes a few thousand Safe C++ programs that pass two borrows of known data (one vector, a vector and its first element's children, two vectors) through each carrier: references, spans, containers, arrays, optionals, variants, pairs and tuples of spans, `[[gsl::Pointer]]` classes, `reference_wrapper`, lambda captures given to an algorithm, callables an algorithm may call with one object twice, and library wrappers (`apply`, `bind`, `function`, `thread`, `async`, `views::zip`). The expected verdict comes from the rule proved in `safe-c-lean/SafeCxx`, never from the compiler:

- At a call, `callOk` (`Defs.lean`): refused iff an argument whose parameter can write (`Arg.mutable`: `T&`, a writable view however passed, a container of writable views) may overlap another argument. What the data owns does not matter here.
- Inside one value, `multiOk`: the same with "can write" read as `ElemKind.moves = mutable && owns`, so two writable views of `int` may overlap and two of `Node` may not.
- A callable an algorithm may call with one object twice is refused iff it takes two or more parameters (a pack counts) and one can write memory-owning data.
- Shapes another stated rule bans (a borrow inside a class, an initializer list of views, a second range given only by its start, a non-const reference to a view, a type not on the library list) are expected refused and reported apart.

`bun gen.ts` prints MATCH / FALSE-ACCEPT / FALSE-REFUSE per family and rebuilds every false accept as plain C++ with callee bodies (`-DBODY`) under ASan. `--check` exits non-zero on any false accept; `--filter REGEX` runs matching ids; `--list` prints ids with expected verdicts. `CXX` and `ASAN_CXX` choose the compilers.
