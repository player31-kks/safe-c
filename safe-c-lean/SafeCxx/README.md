# Safe C++ borrow rules in Lean

A model of the core borrow rules of Safe C++ (`-fsafe-cxx`) and proofs that they are sound against a small
abstract heap. The rules were modeled from their statement, not from the compiler source, so a mismatch
between the two is possible; the last sections list where the statement had to be read one way and what
the proofs assume about the library.

`./check.sh` builds these files with the Safe C model and fails on an unimported file or a skipped proof.

## Files

| File | What |
|---|---|
| `Defs.lean` | Paths and loans, the checker (rules 1 to 6), and the abstract heap and concrete runs it is judged by |
| `Sound.lean` | The soundness theorems |
| `Holes.lean` | Known bug patterns rejected, safe neighbours accepted, and unsound readings of the rules with their bad runs |

## What is modeled

- **Paths (rule 1).** A base (`var`, `param`, `this`, `temp`) and elements: `fld f`; `*` (Interior),
  exactly one step to an element of a library container or view; `**` (AnyDepth), any number of steps,
  fields and the object itself included.
- **Creating borrows (rule 2).** From `&x` (path `x`) or from the loans another borrow holds, then: a field
  adds `field f`; library element access on an owner (`v[i]`, `front`, `begin`, `data`, `optional::operator*`,
  a `string_view` or `span` made from an owner) adds `*`; any other call that borrows from an argument (user
  functions and methods, `std::get`, view-class methods) adds `**`; library element access through a view or
  iterator adds nothing. Paths stop growing at a depth cap; a path at the cap stands for anything deeper.
- **May overlap (rule 3):** same base, compare element by element, stop at the first `*` or `**` and say overlap.
- **Invalidation (rule 4):** walk the common prefix while the elements are equal and are not `**`; `Q` is
  invalidated if it may overlap `P` and has a `*` or `**` at or after the point where the walk stops, or is
  at the depth cap.
- **Call exclusivity (rule 5)** and **scope (rule 6)**. Rule 5 includes the exemption the compiler makes for a
  user function's iterator parameters: arguments of one range (grouped by container type) are not compared,
  and the callee gives each of them the loans of the whole range.
- **The heap.** A place is a base and a list of concrete steps: a field (the sub-object is inline) or
  `elem k`, element `k` of a container. A modifying operation at place `p` may change anything at or inside
  `p`, but moves (frees) only what is below an element step under `p`.
- **Runs.** A program is a list of `bor r e`, `modify e`, `endScope b` and `use r`. A borrow remembers, for
  each loan, a place it may point to and that place's address at the time. A run is bad if it uses a borrow
  (directly, or through it in an expression) whose variable's scope ended or whose memory moved.

## The library assumption

The proofs assume, and the heap encodes, that:

- each element of a library container or view sits in the container's storage, one `elem k` step below it;
- elements are distinct places (`elem k` for different `k`);
- only an operation on the container itself, or on something that owns it, can move or free its elements;
  an operation on an element moves only what is below that element (no element reaches back to its
  container);
- library view and iterator access (`sp[i]`, `*it`, `++it`, `substr`) yields another element of the same
  container, never something deeper;
- the `begin()` and `end()` a range-for calls on its range move or free nothing, so they are not a `modify`
  of the range, when both are declared in a system header, are `__unsafe` (trusted like the library), or have
  a body that only returns a member of `*this` or a standard accessor (`v.begin()`) called on one (a
  copy-on-write `begin()` that detaches stays a `modify`); calls in the loop body are unaffected;
- different bases never share storage.

## Theorems

| Theorem | Says |
|---|---|
| `invalidation_complete` | (a) If a modifying operation at a place of `P` may free the place a loan `Q` points to, rule 4 flags `Q`. |
| `under_flag_cap`, `flag_complete` | (c) The same holds with paths saturated at the depth cap, for loans with bases. |
| `hit_app_any` | A `P` at the cap (standing for `P ++ [**]`) is flagged against at least as much as the longer path. |
| `excl_frame` | (b) If two loans do not may-overlap, a write at or inside a place of the first changes no address or content at or inside a place of the second. |
| `callOk_sound` | (b) For a call rule 5 accepts, every pair of arguments has that property in the direction of each mutable one. |
| `callOkR_sound`, `calleeLoans_range` | (b) With iterator ranges: every pair is exclusive unless both are of one range, and inside the callee each iterator holds the loans of its whole range. |
| `ops_sound` | Rule 2: the loan built for an expression covers every place the expression may evaluate to (with the cap). |
| `conc_sibling` | Changing which element the last step goes to stays inside the same path: why access through a view can add nothing. |
| `check_sound` | (d) and the whole checker: no run of an accepted program uses a borrow out of scope or after its memory was freed. |
| `endScope_kills`, `bor_dead` | (d) Ending a variable's scope invalidates every loan on it; a borrow of a variable already out of scope is invalid from the start. |

`Holes.lean` checks, with the checker as written: `int& r = v[0]; v.push_back(1); r` (rejected);
`f(v, v[0])` (rejected); `s.v[0]` then `s.v.push_back` (rejected) and `s.w.push_back` (accepted); `vv[0][0]`
then `vv[0].push_back` (rejected); `s.get()` (`s.**`) then a change to `s.b` (rejected); an iterator from a
view of `v` then `v.push_back` (rejected); `auto& a = vv[1]; vv[0].push_back(x); a` and range-for over rows
(accepted); a path past the cap; and use after a scope end or a throw. `vecFirst_bad` and `overDeep_bad`
build actual bad runs, so `check_sound` does not hold vacuously. Iterator ranges: two writable iterators into
`v` of different ranges are rejected, of one range accepted; exempting every pair of iterators accepts a
call whose arguments are not exclusive (`allIters_accepts`).

## Where the rules had to be read one way

1. **A `**` equal to a `**` must stop rule 4's walk.** `vector<int>& w = s.vec(); const int& r = s.first();
   w.push_back(1); r;` has both loans `s.**`, naming `s.v` and an element of it. `vecFirst_stated` shows the
   walk that continues through `**` accepts it, `vecFirst_bad` gives the run that reads freed memory, and
   `stated_unsound` states it in general. The current rule stops at `**` (`vecFirst_fixed`). A `*` equal to a
   `*` may continue: both name an element of the same container, and changing an element moves neither it
   nor its siblings.
2. **Element access through a view or iterator must add nothing; it must not add a `*`.** With exact `*`,
   counting a step too many is as unsound as counting one too few. `auto it = vv.begin()` is `vv.*` and
   already names a row; if `*it` added a `*`, then `const int& y = vv[0][0]; (*it).push_back(1); y;` would
   compare `vv.*.*` with `vv.*.*` and keep `y` (`overDeep_accepted`), though the run is bad (`overDeep_bad`).
   `*it`, `it->`, `front`/`back`/`[]` on a `span` or `string_view` all belong here; only access on an owner
   adds `*`. If the compiler decides "owner or view" from the declared type, a reference to a view, a view
   returned by a function and an iterator stored in a struct must all count as views.
3. **Rule 3: a `**` must match the whole rest of the other path.** `s.get().a` and `s.self().b` are `s.**.a`
   and `s.**.b`; compared element by element they look disjoint, but `get()` may return `s.b`
   (`elementwise_unsound`). The checker stops at the first `*` or `**`. (For `*` alone, element by element
   would be sound, since `*` is exactly one step; the checker gives that precision up.) Cost:
   `f(v[0].x, v[1].y)` with a mutable argument is rejected (`tail_cost`).
4. **The depth-cap clause of rule 4 is needed**, for a capped path with no `*` or `**` (`s.a.b.c.d` past cap
   4 stands for anything under `s.a.b.c`, elements included). No clause is needed for `P` at the cap.
5. **Rule 6 says nothing about borrowing a variable after its scope ended.** The model makes such a loan
   invalid from the start.
6. **Shared ownership is outside the model.** `auto b = a; int& y = (*a)[0]; b->push_back(1); y;` with
   `shared_ptr` puts the loans on different bases, and the checker accepts it (`shared_accepted`). The heap
   gives each base its own storage, so nothing here covers it.

## Not modeled

- The allowlist of library functions and which of `*`, `**` or nothing each one adds; the model takes the
  classification as given.
- The library's own correctness, and the library assumption above (in particular `std::string`'s short
  buffer, `std::optional`'s inline payload and `std::array` are treated as element steps, which is
  conservative only if the assumption holds for them).
- Shared ownership (`shared_ptr`, any type whose copies share storage).
- View classes (user-written view types, view fields, lifetimebound annotations and their checks).
- `__unsafe` blocks and signatures.
- Lambdas and captures, coroutines, and borrows stored in objects or globals.
- Templates: the model is of one instantiated function.
- Function calls as a whole: a callee is not run. Rule 5 is checked on argument loans and its consequence
  proved for one write; what a callee returns is rule 2's `**` (somewhere inside the argument).
- Run-time bounds checks, the null check (smart pointers, optionals), and the move check (use after
  `std::move`).
- Control flow: the checker runs straight-line code. Branches, loops and the join of loan sets are not
  modeled; an exception into a handler is modeled only as the `endScope` of each variable it leaves.
- Temporaries' lifetime rules (end of full expression, lifetime extension when bound to a reference): a
  temporary is a base whose `endScope` the program must place.
- Reassigning a reference or a view (rebinding) beyond replacing a borrow's loans with `bor`.
- Threads, and anything Safe C proves separately (ownership, tagged unions, leaks).
