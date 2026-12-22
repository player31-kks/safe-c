# Results

> Juliet was rerun on 2026-12-01 on the current compiler, with the porter updated for its newer rules. The table of ported libraries below was measured before the ownership
> checker was replaced (2026-11-25); for the ports as they are now, see each port's PORT.md in
> [safe-c-notes/ports](../safe-c-notes/ports).

[Back to the README](../README.md)

## How it is checked

Claims are scored against the [NIST Juliet C test suite](https://samate.nist.gov/SARD/test-suites/112),
which pairs a buggy `bad()` function with fixed `good()` versions for each kind of bug.
Safe C must reject or trap every `bad()` and accept every `good()`. A segfault does not
count as caught: only a compiler error or a compiler-inserted trap does. Harness:
`clang/utils/safe-c/juliet.ts`; notes in [safe-c-notes/juliet.md](../safe-c-notes/juliet.md).

**Results, split the way Rust would catch each bug** (2026-11-23):

<!-- generated:juliet -->
| CWE | Rust catches it at | Cases | Safe C at compile time | Safe C at run time (trap) | Missed, fixed input | Missed, needs other input |
|---|---|---|---|---|---|---|
| 476 NULL dereference | compile time | 180 | 180 (100.0%) | 0 (0.0%) | 0 | 0 |
| 690 unchecked return value | compile time | 330 | 330 (100.0%) | 0 (0.0%) | 0 | 0 |
| 415 double free | compile time | 70 | 70 (100.0%) | 0 (0.0%) | 0 | 0 |
| 416 use after free | compile time | 65 | 65 (100.0%) | 0 (0.0%) | 0 | 0 |
| 121 stack buffer overflow | run time | 3037 | 62 (2.0%) | 2975 (97.9%) | 0 | 0 |
| 122 heap buffer overflow | run time | 1618 | 0 (0.0%) | 1560 (96.4%) | 56* | 2 |
| 124 buffer underwrite | run time | 898 | 0 (0.0%) | 898 (100.0%) | 0 | 0 |
| 126 buffer over-read | run time | 790 | 12 (1.5%) | 670 (84.8%) | 102* | 6 |
| 127 buffer under-read | run time | 898 | 0 (0.0%) | 898 (100.0%) | 0 | 0 |
| 369 divide by zero | run time | 444 | 0 (0.0%) | 296 (66.6%) | 36* | 112 |

\* CWE 122: the 56 fixed-input misses are overflow only on 32-bit targets.
\* CWE 126: the 102 fixed-input misses are missing-terminator cases (CWE 170) that cannot over-read under Safe C: local arrays are zero-filled, so the copy stays terminated inside the buffer (Rust requires the same initialization).
\* CWE 369: the 36 fixed-input misses are floating-point division, which is defined (infinity) in C and Rust.

**Bugs Rust rejects at compile time** (null, unchecked returns, double free, use after free): Safe C rejects 100.0% of them at compile time (645 of 645).

**Bugs Rust catches at run time** (bounds, division by zero, where Rust panics): of the 7371 whose bug happens with the harness's input, Safe C traps on 7371 (100.0%); the other 0 get past it. 120 more need an input the harness does not give (a random value, a socket, a file), so a Rust program would not panic on them in this run either, and 194 are not bugs on this target (marked *).

Cases are `strict`: only those whose fixed `good()` version compiles and runs under Safe C after porting (below), 8330 of 11522. Of the rest, 49 use a variable that is set only under a condition known at run time (on the other path it is uninitialized or still null), which Rust rejects too; the others still need porting work. Generated from `safe-c-notes/juliet-port9-2026-12-01.json` by `clang/utils/safe-c/gen-readme.ts`.
<!-- end generated:juliet -->

**How the suite was ported.** Juliet is written for plain C, so its fixed `good()`
versions are rejected as written: in a sample of 90 cases (2026-11-22), not one compiled
unchanged. That is how much code changes to adopt Safe C. [`juliet-port.ts`](../clang/utils/safe-c/juliet-port.ts)
writes a ported copy (the original stays untouched), making the changes a person
porting the code would make. None removes a bug, and each was checked on cases where
the fixed version must run clean and the buggy one must still be caught:

- A pointer that starts as, or is set to, `NULL` is marked `_Nullable`.
- `strcpy`, `strcat`, `strncpy`, `strncat` and their wide versions become checked
  copies that trap on overflow ([`juliet_port.h`](../clang/utils/safe-c/juliet_port.h)).
  `strlcpy` would truncate, hiding the bug, so it is not used.
- A buffer passed to a helper, returned from one, or carried in a struct or union field
  carries its bounds (`__bidi_indexable`), as a Rust slice does.
- The unions and structs Juliet uses only to carry data between functions are `_View`.
- `charVoid`'s fields, which hold a string literal, are typed as static text instead of
  `void *`.
- A local pointer that is given what `malloc`, `calloc` or `realloc` returns is `_Owned
  _Nullable` (11,904 of them).
- A buffer from `ALLOCA` of a constant size is a local array declared at the function's
  top (9,967): the same stack memory for the same lifetime, with a block Safe C knows.
  `ALLOCA(N)` bytes holds the whole elements that fit, so the CWE 131 bug (bytes where
  elements were meant) still overflows it.
- A writable buffer is printed through a helper that checks for its terminator inside the
  call, against the buffer's bounds: Safe C rejects the check at the call, since the
  callee could change the buffer after it. A buffer with no terminator still traps.
- Variants 63 and 64 pass the data pointer's address; Safe C has no rule for a pointer to
  a borrowed pointer, so it travels in a one-field `_View` struct, as the error suggests.
  Variant 34 reads back the union member it wrote (both have the same type and value).
- Where a source function mallocs the data and the caller frees it, the source takes and
  returns an `_Owned` pointer, and variant 31's copy owns the block it passes on.
- The heap cases of 124 and 127 leak their buffer on purpose; it is freed by its own name
  when the function ends, after every use. Variant 15 (a switch on a constant) starts the
  data set, as 08, 11 and 17 do.
- Variant 45 carries data in a global between functions. In the buffer classes (121, 122, 124, 126,
  127, 369) that global is `_Thread_local` and `_Unchecked`, and it is read into a local inside
  `__unsafe` (720 files). The `__unsafe` lifts only the rule on globals that hold pointers; the
  pointer keeps its bounds, so the overflow is still checked where it happens. This is the one
  escape hatch in case code.
- `atoi` becomes `strtol` (1,932 calls): `atoi` is undefined for a number out of range, so
  Safe C rejects it.
- In the fixed versions of 415 and 416, the data Juliet leaves allocated ("Possible memory
  leak here") is freed there (210 places): Safe C rejects a leak. The buggy versions keep theirs.
- The harness ([`juliet_rand.h`](../clang/utils/safe-c/juliet_rand.h)) calls `rand` and
  `srand` by other names (it supplies them; Safe C rejects the C library's, one hidden state
  for every thread) and states the contracts of Juliet's print helpers, as a types file does.

**How Rust would compare** (by reasoning, not measured; we know of no Juliet run in safe
Rust): null, use after free, uninitialized reads and data races are compile errors in
Rust, soundly. Bounds are checked at run time in Rust too, so the random-index cases
above would go unseen there as well, and signed overflow wraps in Rust release builds as
it does here. Bounds and null are checked at the same points Rust checks them. Locals
must be set before use, as in Rust, but heap memory is zero-filled rather than tracked.
On use after free, every pointer outside `__unsafe` is covered in both: Safe C requires every
pointer in a field or global to say whether it owns its target, and every parameter and
return to be a borrow, an owner or tied to a parameter. Both trust declarations they cannot
see into (Rust's `extern "C"`, Safe C's system and legacy headers). Rust is ahead in what
it can express safely: a struct can hold a borrow with a lifetime (`&'a T`), which Safe C
cannot yet, so back-pointers and graphs need `_Unchecked` (used only inside `__unsafe`). On
data races Safe C checks thread arguments, locked data, mutable globals and signal handlers,
but not yet that a counted pointer and its count share a lock, nor shared owners (`Arc`).

**The Lean core.** [safe-c-lean/](../safe-c-lean/) models the rules as a small calculus.
`safe_c_sound` covers bounds, null, casts and integers; `own_sound` covers ownership;
`tag_sound` covers tagged unions ([TAGGED.md](../safe-c-lean/TAGGED.md)) and `drop_sound`
`_Drop` cleanup ([DROP.md](../safe-c-lean/DROP.md)). Building each found a hole the compiler
then fixed: a tag test made a member look written after the tag changed, and a `_Drop_free`
variable could be given a pointer it did not own.
Each theorem is checked by Lean with no unproved steps. They are separate small models,
not one composed result, and they leave out casts between layouts, threads, function
pointers and variadics (each model's README lists what it omits). Nothing proves Clang
implements the models; Juliet, the ports and the fuzzer test that.

**Real code.** The second number is how much code the port changed. Each port is in
[safe-c-notes/ports/](../safe-c-notes/ports/), pristine first, so `git log -p` shows what
it took. The same source builds with Safe C, Apple clang and gcc.

| Library | Lines | What changed | `__unsafe` | Tests under Safe C |
|---|---|---|---|---|
| [jsmn](../safe-c-notes/ports/jsmn/PORT.md) (JSON tokenizer) | 471 | 4 signatures annotated, and `jsmn_alloc_token` takes `tokens` first (a returned borrow comes from the first borrowed parameter) | 0 (7 in its tests, all `va_arg`) | 16/16 |
| [cJSON](../safe-c-notes/ports/cjson/PORT.md) (JSON parser and printer) | 3,512 | about 500 lines: mostly `_Nullable` and bounds annotations, plus 26 `_Returns_owned`, 7 takes-ownership and 5 `lifetimebound`; `sprintf`/`strcpy` to bounded forms | 9 in the library (allocator hooks, string terminators, const casts) | 18/18 |

Both ports found bugs in their test code (unchecked `malloc`, a buffer length that did
not match its buffer) and drove compiler fixes. Porting cJSON to the ownership rules took
51 `_Owned`, 85 `_Exclusive` and 22 `_Take`, raised its `__unsafe` count from 9 to 12 (4 of
them for the doubly linked list's back pointer, which safe Rust expresses with `Rc`/`Weak`;
Safe C has no shared-owner type yet), and
found a soundness hole and a crash in the compiler, both fixed.

**Status.** Early. Every hole found so far is closed and kept as a gate program
(`clang/utils/safe-c/holes`, `races`), and new rounds still find new ones: see
[Limits](#limits). The fuzzer and the Lean models each found holes too
(18 from the first fuzzing pass; 53 programs from the out-argument model on 2026-11-24),
all closed.

## Limits

| | |
|---|---|
| **The compiler is tested, not proved** | the 46 rules are proved sound in Lean, in [models that each leave things out](../safe-c-lean) |
| **Attack rounds** (2026-11-30) | AI agents write programs from the docs to get a memory error accepted. The ninth memory round was the first to find none. The eleventh thread round still found 17 races. All are fixed and kept as tests |
| **Fuzzing** (2026-11-30) | of 20,000 random programs, Safe C accepted 3,169, none with a memory error at run time. It also refused 3,616 correct ones |
| **Library contracts are trusted** | a [types file](types.md) says what a C library frees and how far it reads. Nothing can check that against the library's compiled code, as with Rust's `extern` blocks |
| **Heap contents** | `malloc` and `realloc` return zeroed bytes, but a block another library allocated can bring a few stale bytes through a `realloc` |
