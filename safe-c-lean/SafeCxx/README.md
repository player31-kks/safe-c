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
| `Compose.lean` | Programs of functions and calls, the checker at a call, runs of a whole program, and `program_sound` |
| `Recv.lean` | One recipient judgement (`Recv.check`), programs written with every recipient the compiler lists (`RIns`), and `recipients_sound` |
| `Recipients.lean` | The compiler's `Merge` kinds, each with the constructs and theorems that cover it; `check.sh` fails on a kind with no row |
| `Join.lean` | The order on loan states, the join at an `if` and a loop head, the loop fixpoint, and monotone checker steps |
| `Range.lean` | Iterator ranges: one container per end pair, rule 5 on a range end, and the callee rule (partial) |
| `Shared.lean` | `shared_ptr`: copies share one read-only object; no borrow through a copy outlives it |
| `Flow.lean` | `if` and loops: the join and the fixpoint reject what they must, and checking a loop body once is unsound |
| `Holes.lean` | Known bug patterns rejected, safe neighbours accepted, and unsound readings of the rules with their bad runs |

## What is modeled

- **Paths (rule 1).** A base (`var`, `param`, `this`, `temp`) and elements: `fld f`; `*` (Interior),
  exactly one step to an element of a library container or view; `**` (AnyDepth), any number of steps,
  fields and the object itself included; `idx k`, exactly element `k` of a library container (the element
  pass `k` of a range-for binds).
- **Creating borrows (rule 2).** From `&x` (path `x`) or from the loans another borrow holds, then: a field
  adds `field f`; library element access on an owner (`v[i]`, `front`, `begin`, `data`, `optional::operator*`,
  a `string_view` or `span` made from an owner) adds `*`; any other call that borrows from an argument (user
  functions and methods, `std::get`, view-class methods) adds `**`; library element access through a view or
  iterator adds nothing (and turns each `idx k` into `*`); the element of range-for pass `k` adds `idx k`.
  Paths stop growing at a depth cap; a path at the cap stands for anything deeper.
- **May overlap (rule 3):** same base, compare element by element, stop at the first `*` or `**` and say
  overlap. Two `idx` steps compare their indices.
- **Invalidation (rule 4):** walk the common prefix while the elements are equal and are not `**`; `Q` is
  invalidated if it may overlap `P` and has a `*`, `**` or `idx` at or after the point where the walk stops,
  or is at the depth cap. An `idx k` continues the walk against a `*` or the same `idx k`.
- **Call exclusivity (rule 5)** and **scope (rule 6)**. Rule 5 includes the exemption the compiler makes for a
  user function's iterator parameters: arguments of one range (grouped by container type) are not compared,
  and the callee gives each of them the loans of the whole range.
- **The heap.** A place is a base and a list of concrete steps: a field (the sub-object is inline) or
  `elem k`, element `k` of a container. A modifying operation at place `p` may change anything at or inside
  `p`, but moves (frees) only what is below an element step under `p`.
- **Runs.** A program is a list of `bor r e`, `modify e`, `endScope b`, `use r` and `multi r es`. A borrow
  remembers, for each loan, a place it may point to and that place's address at the time. A run is bad if
  it uses a borrow (directly, or through it in an expression) whose variable's scope ended or whose memory
  moved.
- **Values holding several borrows.** `multi r es` makes `r` a container of views
  (`vector<span<Node>> views{a, b}`), one element per borrow in `es`, each with a kind: whether a write can
  go through it (non-const) and whether what it points to may own memory (a write there may move or free
  something below it). As in the compiler, `r` holds the loans of all its elements, and access through it
  (`views[i][j]`, `⟨.held r, os⟩`) gives a borrow with all of them; a `modify` through it writes at the
  place of one element.
- **The overlap rule.** Checked when a value holding several borrows is built (`multi`, or the elements
  of a `.many` argument at a call), on the loans of its elements (`multiOk`). Each element is a rule 5
  argument with its loans, that can write if a write through it may move memory (non-const, and what it
  points to may own memory). So an element that can move memory must not may-overlap (rule 3) any other
  element, whatever the other's kind, and two elements neither of which can move memory are not compared.
  Putting one borrow in twice (`vector<span<Node>>(2, s)`, or copying an element into another slot)
  overlaps itself. `check` is rules 2 to 6 (`checkFlow`) plus this rule. In one function the union of
  loans already catches an overlap (`nested_views_local`); the rule is for the function the value is handed to,
  which sees the places reached through its parameter as distinct elements of one container and may rely
  on that. That function is modeled by `σ`, the map from the places it names to the places at run time:
  element `k` of the parameter is the place the value's `k`-th borrow points to.
- **Range-for** (`rangeFor`). `for (auto& x : c) body` over a container that owns its elements, run for `n`
  passes, is checked unrolled: the loop's iterator borrows `c.*` (`begin()`); each pass uses it, binds `x` to
  `c.[k]` (`idx k`) and runs the body of pass `k`; the loop's last test uses the iterator once more. So loans
  taken through `x` in different passes do not overlap (rule 3), and a container filled with a view of each
  pass's element passes the overlap rule (`passes_multiOk`). A change to `c` in the body (which may
  reallocate) invalidates the iterator (rule 4, `modify_range_kills_iter`), and the next pass's use of it is
  rejected; a change to `x` does not (`modify_elem_keeps_iter`). No new checker rule is needed: `idx` is a
  path element, and `check_sound` and `program_sound` hold over paths with it. The compiler checks the body
  once, so it cannot tell two loans apart by one pass index where the index repeats, and falls back to `*`
  there: nested loops over `c`, two loops over `c` into one container, a borrow of `c` itself. The model,
  unrolled, sees the repeated index and rejects the same programs (`loop_nested`, `loop_twice`,
  `loop_whole`). The model uses the index in rules 3, 4 and 5; the compiler only in the overlap check, which
  is more conservative.
- **A lambda passed straight to a library algorithm** (`Lam`, `algStep`).
  `std::for_each(v.begin(), v.end(), [&](int& e) { out.push_back(e); })`: the lambda runs only during the
  call, so its by-reference captures are borrows for the call only (`alg_keeps_no_borrow`). The call is a call
  of a function whose parameters are the range and one reference per capture, and whose body (the algorithm
  running the lambda) may write through the range and through each capture its kind allows. The rule is the
  call-site rule with the captures as extra arguments (`alg_step`, by definition), so `call_bridge` and
  `program_sound` cover it (`alg_bridge`). Rule 5 then compares each capture with the range and each pair
  of captures (finding 9).
- **Control flow** (`Join.lean`, `PIns.br`, `PIns.loop`). The checker is a dataflow analysis over `if` and
  loops, as the compiler's is. At the end of an `if` a borrow holds the union of what each branch gave it, a
  loan ended on either path is ended, and a variable dead on either path is dead (`join`). At a loop the state
  at the head is a fixpoint: the entry state joined with what each pass of the body gives, until a pass adds
  nothing (`iterFix`, at most `loopFuel` rounds, else the loop is rejected); the body and the code after the
  loop are checked from it. A run takes one branch, or runs the body any number of times. `enterScope b`
  begins a new lifetime of a variable declared in a loop body. The proof runs on the state of the path the run
  took, which is below the checker's joined state (`Le`): every step of the checker is monotone (`stepA_mono`,
  `stepP_call_mono`), so the straight-line proof and the call bridge apply to the path's state unchanged
  (`prun_sound`, `prog_run_sound`). The fixpoint test compares states on the names the function writes
  (`Dom`, `leOn_le`). `Flow.lean`: the join rejects `if (c) r = &v[0]; else r = &w[0]; v.push_back(1); *r`
  (`if_join_rejects`) and a push on one path (`if_kill_one_path`); `int& r = v[0]; while (c) { *r;
  v.push_back(1); }` is rejected (`loop_fix_rejects`), checking its body once accepts it
  (`loop_one_pass_accepts`), and its run of two passes reads freed memory (`loop_bad`). A borrow taken again
  each pass, a loop-local variable, and a borrow that grows each pass up to the depth cap are accepted.
- **Indirect calls** (`PIns.icall ps args`). A call through a function pointer, a virtual function or a
  `std::function`: the run calls any function of the program whose parameters are `ps`, and the checker knows
  only `ps` (`stepI`). It is the direct call's step, except that rule 5 is not needed where no parameter owns
  anything (`noOwn`: references to numbers or enums, what the compiler allows through a function pointer;
  SCX0152 refuses any other), since a write through such a parameter moves nothing. `icall_bridge`: at a call
  the step accepts, the frame of every function with that signature is right, so `program_sound` holds with
  indirect calls. `fp_ints_ok`, `virtual_overlap`, `function_kills` in `Flow.lean`; the compiler gives the same
  verdicts (`fp(x, x)` with `int&` parameters accepted, `b.push(v, v[0])` and a `std::function` that may
  change `v` rejected).
- **`shared_ptr`** (`Shared.lean`). Copies of one pointer share one object; a borrow taken through a copy is a
  loan on that copy; `b = a`, `a.reset()`, a move or a scope end change the copy and end its loans (rule 4);
  nothing may change the object through any copy (SCX0085). The run counts the copies that point to the object
  and frees it when the last one lets go. `shared_sound`: no accepted sequence uses a borrow into the object
  after it is freed or its contents move, however many copies share it and in whatever order they let go. A
  read-only alias is never compared by rule 5 (`readonly_compat`), so it cannot break exclusivity.
- **Returned borrows** (`PIns.callR r f args`, `checkFn`). `T& r = f(args)`: the callee's result is what its
  borrow `retB` holds when its body ends. The callee's side (`retOk`): every loan of the result is valid and on
  a reference parameter, never on its own variables or temporaries, the compiler's rule that a returned borrow
  comes from a `[[clang::lifetimebound]]` parameter, with every reference parameter taken as one. The caller's
  side (`retStep`): `r` holds the arguments' loans, each extended by `**` (rule 2's call). A view returned by a
  function, or a struct holding borrows, is such a result, holding the loans of its fields (`multi`).
  `callR_rel`: after the call every place `r` points to is below a loan of an argument and was valid when the
  call returned, so rule 4 and 6 in the caller end `r` before what it borrows from moves or goes out of scope;
  `program_sound_ret` is `program_sound` with results (`program_sound` is the case of bodies that return no
  borrow). `Flow.lean`: `first_ok`, `local_rejected`, `first_then_push` (rejected), `first_other_safe`.
- **Every recipient** (`Recv.lean`). A recipient is anything that receives several borrows at once and relies
  on them being apart: a call, a constructor, a container or aggregate, a lambda. Each is one check,
  `Recv.check`: every input is valid, and no two inputs may overlap (rule 3) when the recipient can write through
  one of them (a frame: the parameter's kind; a value: a write through the element may move memory). A body is
  written with `RIns`, one construct per recipient, and each elaborates to a call or a value built:
  - `call`: a function, method (object first), operator, user-defined literal, or coroutine call (`call_recv`);
  - `ctor x f rs`: `T x(a, b)`, a call of the constructor `f`, after which `x` holds the borrows;
  - `fwd obj x kx f rs`: `v.emplace_back(a, b)`, `std::optional<T>(std::in_place, a, b)`, `o.emplace(a, b)`. A
    library call whose recipient is the constructor `f`: the forwarded borrows are checked with `f`'s parameter
    kinds, not the library function's, then `obj` is changed and `x` holds the borrows;
  - `agg`: `Two{a, b}`, an array or list of views (`multi_recv`);
  - `store x kx es`: `t[i] = s`, `v.push_back(s)`: the value `x` receives its own contents and the new borrows.
    Checking each store against everything the value holds gives the finished value the overlap property, element
    by element, in both directions (`store_recv`);
  - `lam f caps args`: a lambda that runs only during the call (given to an algorithm, a `noescape` parameter, or
    called at once), a call of its body with the captures then the arguments. The compiler refuses a lambda that
    borrows and may outlive the call;
  - `callback f e`: the library calls `f` with elements `e` of a range, possibly the same one for every
    parameter. The check passes only if the parameters cannot write, which is the compiler's rule for callbacks;
  - `captureBy f args x kx es`: a call with a `[[clang::lifetime_capture_by(out)]]` argument, then a store into
    `out`. This ties the out-parameter step to a call: a store has the effect of `outFlow` (`store_effect`).

  `recv_checked`: every recipient the checker accepts passes `Recv.check` on its inputs.

## Calls

`Compose.lean` runs whole programs. A program is a set of functions, each a parameter list and a body; a
body is the instructions above plus `call f args`, `br t e` (`if`) and `loop b`. A parameter is a reference with a kind (`T&` or
`const T&`, and whether `T` may own memory) or a value holding several borrows with a kind per element.
An argument is a borrow expression, or one per element.

- **The checker at a call** (`stepP`): every argument's borrows are valid; rule 5 on the argument loans
  (an argument can write if its parameter's kind can); the overlap rule on each value holding several
  borrows; then the call is a `modify` through every argument that can write, so rule 4 ends the borrows
  those writes may free. A function is checked on its own (`checkP`), knowing of its callees only their
  parameter kinds.
- **Runs** (`PRun`, `PBad`). The program has one heap. Each function runs in a frame: `σ` gives the
  heap place of each place the function names, `kd` its kind. A function at call depth `d` keeps its own
  storage under a `fld d` step, so frames never share storage. A call binds each parameter to a place
  its argument may point to (one per element for a value holding several borrows) and runs the callee's
  body from no borrows on the same heap; calls nest to any depth, recursion included. A run is bad if it
  uses a dangling borrow (or a dangling argument) in any frame.

```lean
theorem program_sound {cap P} (hP : ∀ f, checkP cap P (P f).body = true) (f : Nat) (G : Heap) :
    ¬ PBad P Fr.entry (CSt.init G) (P f).body
```

The proof: every frame of a run is right (`FrOk`): each write it may make moves, among its places, only
what a write at the place it named may move. The entry frame is right. At a call the checker accepts,
the callee's frame is right (`call_bridge`): two parameters reached through different arguments do not
overlap when either can write (rule 5), places reached through one element are below that element's
place, and a write through an element that may move memory moves no place of another element of the same
value (the overlap rule, through `multiOk_apart`). This is
`Faithful` (`call_faithful`), so the straight-line proof (`step_pres`) runs in every frame. What a call
does to the caller is a sequence of writes below the places of arguments that can write, or in callee
storage, which the caller cannot reach (`eff_lift`, `prun_eff`); rule 4 at the call ends every borrow such
a write may free (`call_rel`). The proof is by induction on the bad run, so on call depth.

`Standing`, the hypothesis of `callee_sound_multi`, is stronger than what holds at a call: two `const T&`
arguments may be one place, and rule 5 allows it. The bridge proves what is needed instead: apartness
between a place a write may go to and every other place. For the elements of one value that is `Apart`:
the place of an element that can move memory is neither at nor inside another element's place, nor the
other way round.

**Why the overlap rule gives `Apart`** (`multiOk_apart`). Each element points at run time to a place
inside one of its own loans (`Covers`, which rule 2 gives every borrow: `evalA_sound`). If two such places
are on one base and one is at or inside the other, their loans may overlap (`mayOv_conservative`: rule 3
is conservative). That is proved for the path model from `prefix_ov`, not assumed. The overlap rule
compares every element that can move memory with every other element, so the places are apart.

**Out-parameters** (`outFlow outs ins`). A callee may store a borrow it is given into an argument it may
change (a non-const reference or pointer, a span of views, the object of a non-const method). The
checker's rule: after the call, the loans each such argument holds are its own and those of the call's
other arguments. The step adds them (`stepA`), and in a run the borrow may then point to any of those
places (`StepW.outFlow`). `step_pres` covers the step, so `check_sound` and `program_sound` hold for
programs with it; `outparam_flow` and `outparam_no_flow` in `Holes.lean` show a use after the stored
borrow's scope ends is rejected with the step and accepted without it. What is proved and what is
assumed:

- Proved: a run in which the argument may afterwards point to any place its old loans or the other
  arguments' loans name, and nowhere else, never uses a dangling borrow.
- Assumed, not proved: that is what a callee can do. A checked callee may store only its arguments'
  borrows there (the compiler refuses storing a borrow of its own local or a by-value parameter, as it
  refuses returning one, by keeping a changeable parameter's contents live to the end); a trusted callee
  (a declaration, an `__unsafe` body) is trusted to keep to it, or to its `[[clang::lifetime_capture_by]]`
  attributes, which narrow `ins` per argument. That a run in which the callee stores fewer places is
  covered (the may-point set only shrinks) is not proved as a lemma. `RIns.captureBy` in `Recv.lean` ties the
  step to a call: the call, then a store into `out`, whose effect is `outFlow` (`store_effect`).

For every recipient:

```lean
theorem recipients_sound {cap : Nat} {P : RProg} (hP : ∀ f, checkR cap P (P f).body = true) (f : Nat) (G : Heap) :
    ¬ PBad P.elab Fr.entry (CSt.init G) (P.elab f).body
```

A program of plain calls is a program of recipients, so it implies `program_sound`
(`program_sound_of_recipients`). `Recipients.lean` lists each kind the compiler marks `Merge` in
`clang/include/clang/Sema/SafeCXXKinds.def` with the constructs and theorems that cover it; `check.sh` fails if
a `Merge` kind has no row or a row is not a `Merge` kind, and the build fails if a row names a construct or
theorem that does not exist.

`program_sound` and `recipients_sound` rest on these assumptions, beyond the library assumption below:

- **Kinds are right.** A write goes only where the place's kind allows it (the compiler's const check),
  and a write where the kind owns nothing moves nothing (`FW`). A call binds a parameter only to a place
  whose kind it fits: a `T&` to a non-const place, a parameter that owns nothing to a place that owns
  nothing (`Typed`). How the compiler derives kinds from C++ types is not modeled.
- **A callee is a checked function.** Every function body passes `checkP`. Library functions are not
  bodies here; they are the `modify` and `bor` steps of the straight-line model.
- **An algorithm given a lambda is a function of the range and the captures.** The library algorithm does
  nothing to its range but what the range parameter's kind allows (`for_each` over `int`s writes elements
  and moves nothing), runs the lambda only during the call, and keeps no copy of it. The range
  `[first, last)` is one argument holding the loans of both ends, so the iterator-range exemption below is
  not needed for it.
- **The iterator-range exemption is proved only in part** (`Range.lean`). `program_sound` covers calls checked
  with `callOk`. Proved: the compiler's check on a range end pair (one path, at most one element step,
  SCX0003) puts both ends in one container (`range_one_container`), and rule 5 against the other arguments sees
  the range end as its container (`ov_fieldsStar`). So `f(first, last, x)` with one pair reads as `f(c, x)`,
  the callee reaching each iterator as an element of `c`, and `program_sound` covers that reading (with rule 4
  at the call ending borrows of `c` itself, stricter than the compiler's `c.*`). The callee rule, all
  iterator parameters of one type are one range, is what rejects a callee that keeps one pair and changes
  memory through the other (`range_callee_rejects`; checked one parameter per iterator it is accepted,
  `range_split_callee_accepts`). Not proved: several pairs of one type, from different containers or from one
  container twice. The callee names them all as elements of one container, while at run time they are
  elements of up to one container per pair, an element possibly reached through two pairs. A frame picture for
  that needs a binding from the callee's elements of the range to elements of several containers, shared
  between pairs. The call itself is not refused, so across pairs the exemption rests on the callee check.
- **A library function that forwards arguments to a constructor runs that constructor on them** (`emplace_back`,
  `emplace`, `std::in_place`) and does nothing else with them, so the recipient is the constructor and its
  parameter kinds are the ones checked (`RIns.fwd`). Reading the forwarded arguments as read-only, because the
  library function only forwards them, is unsound (`fwd_asConst_bad`).
- **A library callback may get any elements of its range**, the same one for several parameters. The model
  binds every parameter to some element (`RIns.callback`), which covers that; a library that passes a callback
  something else (a copy, an accumulator) is outside it.
- **A value keeps the loans its elements had when they went in.** It holds copies of the views, so rebinding the
  borrow a copy was made from does not change it. The model checks a value where it is built or stored into
  (`agg`, `store`) and again where a function is given it as elements (a `.many` argument); that the second check
  always passes when the first did is argued, not proved over runs.

## The library assumption

The proofs assume, and the heap encodes, that:

- each element of a library container or view sits in the container's storage, one `elem k` step below it;
- elements are distinct places (`elem k` for different `k`). This holds of a container's own storage, not of
  the places reached through a container of views: two of its views may point to the same place or one
  inside the other. The overlap rule is what makes a function given such a value right to treat those
  places as distinct elements;
- only an operation on the container itself, or on something that owns it, can move or free its elements;
  an operation on an element moves only what is below that element (no element reaches back to its
  container);
- library view and iterator access (`sp[i]`, `*it`, `++it`, `substr`) yields another element of the same
  container, never something deeper;
- the `begin()` and `end()` a range-for calls on its range move or free nothing, so they are not a `modify`
  of the range, when both are declared in a system header, are `__unsafe` (trusted like the library), or have
  a body that only returns a member of `*this` or a standard accessor (`v.begin()`) called on one (a
  copy-on-write `begin()` that detaches stays a `modify`); calls in the loop body are unaffected;
- different bases never share storage;
- a range-for over a container that owns its elements, and that nothing changes during the loop, reaches a
  different element in each pass. The model names pass `k`'s element `elem k`; only that the elements are
  different matters, since the heap treats all element indices alike. A change to the container during the
  loop is rejected (it invalidates the iterator), so the assumption is needed only for loops the checker
  accepts.

For a function given a value holding several borrows, the proofs also assume:

- **Standing** (`Standing`, a hypothesis of `callee_sound_multi`): every pair of places that are not both
  reached through the value's elements is as apart at run time as the function takes it to be: the
  function's own places, its other parameters, and the places reached through the value do not own each
  other. This is "different bases never share storage" said through `σ`. It holds for `atElems`, the `σ`
  that keeps the function's storage apart from the caller's (`atElems_standing`), whatever places the
  elements point to, so `callee_sound_atElems` needs only the overlap rule and that each element points
  inside its own loans (`Covers`).
- **Elements apart** (`ElemsApart`, a hypothesis of `callee_sound_multi`): through `σ`, a write through
  an element that can move memory moves no place reached through another element. For `atElems` it
  follows from `Apart` (`atElems_apart`), so from the overlap rule.
- **Kinds are right.** A write never goes through an element that is not writable (the compiler's const
  check), and a write through an element whose target owns nothing (trivially destructible) moves nothing
  (`RealWrite`).
- **One place per element.** Element `k` of the parameter stands for one place, the one the value's `k`-th
  borrow points to (`ElemsAt`); steps below it are steps below that place. A span element's other elements
  (`views[0][1]`) are not modeled as separate places.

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
| `conc_sibling` | Changing which element the last step goes to stays inside the same path once pass indices are forgotten: why access through a view can add nothing (and must turn `idx` into `*`). |
| `check_sound`, `checkFlow_sound` | (d) and the whole checker: no run of an accepted program uses a borrow out of scope or after its memory was freed. Runs include `multi`; this needs only rules 2 to 6. |
| `endScope_kills`, `bor_dead` | (d) Ending a variable's scope invalidates every loan on it; a borrow of a variable already out of scope is invalid from the start. |
| `multi_step_ok` | A value holding several borrows that the checker builds passes the overlap rule on its elements' loans. |
| `mayOv_conservative` | Rule 3 is conservative: two places on one base, one at or inside the other, in two loans, make the loans may-overlap. |
| `multiOk_apart` | (e) The key lemma: a value that passes the overlap rule, each element pointing inside its own loans, has its elements `Apart`. |
| `callee_sound` | (e) If every real write, seen through `σ`, is a write at the place the function named (`Faithful`), no run of its accepted body is bad on the real heap. |
| `moved_reflects`, `multi_faithful` | (e) Under `ElemsApart`, `ElemsAt` and `Standing`, `σ` is `Faithful`. |
| `atElems_apart` | (e) `Apart` places give `ElemsApart` through `atElems`. |
| `callee_sound_multi`, `callee_sound_atElems` | (e) A function given a value whose elements are apart never uses a dangling borrow; for `atElems`, if the value passes the overlap rule and each element points inside its own loans. |
| `call_bridge`, `call_faithful` | (f) At a call the caller's checker accepts, the callee's frame is right (`FrOk`): its parameters are as apart as it assumes, and every write it may make is `Faithful`. |
| `call_rel` | (f) After a call, every caller borrow rule 4 kept still points where it did, whatever the callee and its callees did. |
| `stepA_mono`, `stepP_call_mono` | Every checker step is monotone: from a state below (fewer loans, fewer ended), it succeeds and ends below. |
| `iterFix_spec`, `leOn_le`, `loop_inv` | A loop head state found by `iterFix` is above the entry state and a fixpoint of the body. |
| `icall_bridge` | At an indirect call the step accepts from the signature alone, the frame of every function with that signature is right. |
| `callR_rel`, `program_sound_ret` | A borrow a call returns points below a loan of an argument and is valid at the return; no run of a program whose functions pass `checkFn` uses a dangling borrow. |
| `prun_sound` | A run along any path through `if` and loops ends in a state below the checker's, related to it by `Rel`. |
| `program_sound` | (f) If every function body passes the checker, no run of the program, along any path through its `if`s and loops, at any call depth, uses a dangling borrow. |
| `ov_pass_ne`, `pass_apart` | (g) Loans of different range-for passes, below a common field prefix, do not may-overlap, and places inside them are apart. |
| `passes_multiOk`, `passes_apart` | (g) A container filled with one view per pass passes the overlap rule, whatever the kind, so its elements are `Apart` at run time. |
| `modify_range_kills_iter`, `modify_elem_keeps_iter` | (g) A change to the container invalidates the loop's iterator; a change to the pass's element does not. |
| `alg_step` | (h) The rule at a call of an algorithm with a lambda is the checker's call step with the captures as extra arguments. |
| `alg_bridge`, `alg_keeps_no_borrow` | (h) At an algorithm call the rule accepts, the callee's frame is right (`call_bridge`); after it the caller holds no borrow of the lambda. |
| `recv_checked` | Every recipient the checker accepts passes the one overlap check (`Recv.check`) on its inputs, with the recipient's kinds. |
| `call_recv`, `multi_recv` | A call is the recipient whose kinds are the callee's parameters; building a value is the recipient whose kinds are "a write through it may move memory". |
| `store_recv`, `store_effect` | A store checked against everything the value holds gives the value the overlap property element by element; its effect is `outFlow`. |
| `recipients_sound`, `program_sound_of_recipients` | No run of a program written with every recipient kind, accepted by the checker, uses a dangling borrow; this implies `program_sound`. |

`Holes.lean` checks, with the checker as written: `int& r = v[0]; v.push_back(1); r` (rejected);
`f(v, v[0])` (rejected); `s.v[0]` then `s.v.push_back` (rejected) and `s.w.push_back` (accepted); `vv[0][0]`
then `vv[0].push_back` (rejected); `s.get()` (`s.**`) then a change to `s.b` (rejected); an iterator from a
view of `v` then `v.push_back` (rejected); `auto& a = vv[1]; vv[0].push_back(x); a` and range-for over rows
(accepted); a path past the cap; and use after a scope end or a throw. `vecFirst_bad` and `overDeep_bad`
build actual bad runs, so `check_sound` does not hold vacuously. Iterator ranges: two writable iterators into
`v` of different ranges are rejected, of one range accepted; exempting every pair of iterators accepts a
call whose arguments are not exclusive (`allIters_accepts`). Values holding several borrows:
`vector<span<Node>>` with views of `roots` and `roots[0].children` is accepted without the overlap rule
(`nested_views_flow`) and rejected with it (`nested_views_rule`), at the second element (`nested_views_first`,
`nested_views_second`), as is the fill constructor (`fill_rule`); one element, `span<const Node>` and `span<int>`
are accepted, and so are two writable spans of two different variables (`disjoint_views`). A writable
span with a const span into it is rejected in either order (`mixed_views`, `mixed_views_rev`). The body of
`visit` is accepted (`visit_accepted`) and its run on those places reads freed memory (`visit_bad`,
`noRule_unsound`, and `visit_bad_mixed` with the second element const); the function's picture of its
places is what fails (`nested_views_not_faithful`). With `span<int>` or `span<const Node>` elements on the same
places no run is bad (`visit_ints_safe`, `visit_const_safe`). With spans of `roots` and `others` no run of
`visit` is bad wherever in their loans the spans point (`visit_disjoint_safe`); as a whole program,
`visit({span(roots), span(others)})` passes the checker and `program_sound` applies
(`visit_call_disjoint_safe`), while the overlapping call is rejected (`visit_call_nested_views`).
Calls: `int& r = v[0]; push(v); r;` with `push` writing through its parameter is rejected
(`call_ends_elem`) and has a bad run (`callerBody_bad`, so `program_sound` is not vacuous); `push(w)` is
accepted (`call_other_ok`); `swap(v, v[0])` with a writable first parameter is rejected (`call_overlap`).
Range-for over `rows`: a span of each pass's `row` into `views` is accepted (`loop_views_ok`), and was
rejected without pass indices (`loop_views_star`); two spans of one pass's row are rejected
(`loop_views_twice`); `row.push_back` then its span is accepted (`loop_change_row`), the other order rejected
(`loop_span_then_change`); `rows.push_back` in the body is rejected with one pass or two (`loop_push_rows`,
`loop_push_rows_one`); nested loops over `rows`, two loops over `rows` into one container, and a view of
`rows` next to the views of its rows are rejected (`loop_nested`, `loop_twice`, `loop_whole`). As a whole
program, filling `views` in a loop and calling `visit(views)` passes the checker and `program_sound` applies
(`loop_call_safe`). Algorithms: a lambda capturing `v` while `for_each` walks `v` is rejected
(`alg_capture_range`); one capturing `out` is accepted and no run is bad (`alg_capture_out_safe`). Captures
compared only with the range accept `int& e = v[0]; for_each(w, [&] { v.push_back(1); e; })`
(`rangeOnly_accepts`), whose run reads freed memory (`algVE_bad`); the call-site rule rejects it
(`alg_captures_overlap`, `alg_rejects`).
Recipients, on the spike programs: `v.emplace_back(a, b)` with writable views of `roots` and `roots[0]` is
rejected with the constructor's kinds (`fwd_rejects`); read as read-only forwarded arguments it is accepted
(`fwd_asConst_accepts`) and the run with the real constructor reads freed memory (`fwd_asConst_bad`). A
callback with writable parameters is rejected (`callback_writable_rejected`); a step that skips the check
accepts it (`callback_unchecked_accepts`), its body passes, and the library handing it one element twice reads
freed memory (`callback_writable_bad`); with read-only parameters it is accepted and no run is bad
(`callback_const_safe`). `Two{a, b}`, `T x(a, b)`, a second store into an array of views, a capture with a call
argument into it, and `push(v, v[0])` with `lifetime_capture_by` are rejected; the same with places apart are
accepted (`aggregate_*`, `ctor_*`, `store_*`, `lambda_*`, `capture_by_*`).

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
6. **Shared ownership needs SCX0085.** `auto b = a; int& y = (*a)[0]; b->push_back(1); y;` with
   `shared_ptr` puts the loans on different bases, and rules 2 to 6 accept it (`shared_accepted`,
   `Shared.write_accepted_without_ro`); the run reads moved memory (`Shared.write_unsound`). The compiler
   refuses any change through a `shared_ptr` (SCX0085), and with that rule no run is bad (`Shared.shared_sound`).
7. **The overlap rule must compare in both directions.** An element that cannot move memory (a const
   span) put into a value next to one that can must still be compared with it, whichever goes in first.
   `{span<Node>(roots), span<const Node>(roots[0].children)}` handed to `visit`, which takes
   `const Node& y = views[1][0]` and then reserves `views[0][0].children`, reads freed memory
   (`visit_bad_mixed`). A check made only when the element going in can move memory, against the elements
   already there, misses it when the const span goes in second. The model compares every pair where
   either element can move memory (`multiOk` is rule 5 with "can write" read as "can move memory").
8. **Access through a view or iterator must forget pass indices.** `thru` may move to a sibling element, and
   a sibling of element `k` is not element `k`: keeping `idx k` there would let two loans look apart that
   point to one element. `thru` turns every `idx k` into `*` (`conc_sibling`). In the compiler's terms: a loan
   reached through an iterator or view taken from `x` (not through `x` itself or its sub-places) is not a
   loan of one pass.
9. **A lambda's captures must be compared with each other, not only with the range.** The lambda's body sees
   each capture as its own reference, so two captures that overlap, one of them written, break its picture.
   `int& e = v[0]; std::for_each(w.begin(), w.end(), [&](int) { v.push_back(1); (void)e; });` has a body that
   passes the checker, captures that are both apart from the range `w`, and a run that reads freed memory
   (`algVE_bad`). Rule 5 over all arguments, captures included, rejects it (`alg_captures_overlap`). The
   compiler passes a lambda as one argument holding the loans of all its captures, which compares captures
   with the range only; once a lambda may write through a capture, it must also compare the captures with
   each other where one of them is written (or check the lambda's body knowing what each capture borrows).

## Not modeled

- The allowlist of library functions and which of `*`, `**` or nothing each one adds; the model takes the
  classification as given.
- The library's own correctness, and the library assumption above (in particular `std::string`'s short
  buffer, `std::optional`'s inline payload and `std::array` are treated as element steps, which is
  conservative only if the assumption holds for them).
- Shared ownership beyond `shared_ptr` of a read-only object (`Shared.lean`): another type whose copies share
  storage, and the `Shared` model joined to the heap and calls of `program_sound` (it is its own small model of
  copies, borrows through them and the object's lifetime).
- View classes' own checks (a view field pointing into its own object, a view method returning `*this`), and
  `lifetimebound` on some parameters only: the model gives a result the loans of every argument (sound, and
  stricter than the annotation); the subset is the same proof with the subset, not written.
- `__unsafe` blocks and signatures.
- Lambdas beyond one that runs only during a call (`RIns.lam`; the compiler refuses a lambda that borrows and
  may outlive the call), coroutines beyond `co_await` (a `suspend` step: other code runs that
  writes only storage of its own, so every loan stays as it was), and borrows stored in objects or globals.
- Templates: no model needed. The checker runs on each instantiation, and the model is of one instantiated
  function.
- Of calls (see "Calls" above): a returned borrow into a value parameter's elements (a `.many` parameter;
  `retOk` refuses it); the iterator-range exemption across several pairs of one type (see above); calls into
  the library, which are
  `modify` and `bor` steps under the library assumption, not runs of library code.
- Run-time bounds checks, the null check (smart pointers, optionals), and the move check (use after
  `std::move`).
- Control flow beyond `if` and loops (those are covered: `program_sound`, `prun_sound`): `break`, `continue`,
  early `return` and `goto` are not edges of the model, so the state a `break` leaves the loop with is not
  joined into the loop's exit state; `switch` is a chain of `if`s only without fallthrough. Range-for is still
  checked unrolled where pass indices matter (`rangeFor`). An exception into a handler is modeled only as the
  `endScope` of each variable it leaves.
- Temporaries' lifetime rules (end of full expression, lifetime extension when bound to a reference): a
  temporary is a base whose `endScope` the program must place.
- Reassigning a reference or a view (rebinding) beyond replacing a borrow's loans with `bor`.
- Threads, and anything Safe C proves separately (ownership, tagged unions, leaks).
- Of the overlap rule: how the compiler decides an element's kind from its type (non-const, not trivially
  destructible, reached through a reference, pointer, iterator, span, std holder, base or field of a
  checked view class); the model takes the kind as given. That `optional`, `unique_ptr` and `shared_ptr`
  hold one view at most is the one-element case. A library that hands elements of a range to a
  callback is `RIns.callback`. A value built by a sequence of insertions (`push_back`, `emplace`, assigning an
  element) is checked at each insertion against everything already in it, which gives the finished value the
  overlap property in both directions (`store_recv`, finding 7). Parameter and return types are covered only as the
  value a caller formed; a value later changed (an element replaced, removed or reordered) is not modeled.
