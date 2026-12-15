<p align="center">
  <img src="assets/logo-c.svg" alt="Safe C" width="96">
  <img src="assets/logo-cxx.svg" alt="Safe C++" width="96">
</p>

# Safe C and Safe C++

**C and C++ with compile-time memory safety guarantees as strong as Rust.** *[Online playground](https://safe-c-project.github.io/playground/)*

**Goal:** if `safecc` or `safec++` compiles it, it is as safe as Rust.

**Status:** alpha, ready for testing

*Note: This project is very different from [Fil-C](https://fil-c.org). [Learn more](#compared-to-fil-c).*

<p align="center">
  <img src="assets/error-c.svg" alt="safecc rejects reading score after free(score); clang -Wall -Wextra gives no warning" width="410">
  <img src="assets/error-cxx.svg" alt="safec++ rejects using a reference into a vector after push_back; clang++ -Wall -Wextra gives no warning" width="410">
</p>

**User Feedback**

*"Super cool"*<br>
Filip Pizło, creator of Fil-C, on Safe C ([post](https://x.com/filpizlo/status/2128330301906796618))

*"I think this is very very promising and I found some problems in our code!... We already run clang-tidy, Coverity, SonarQube and ASan/TSan/UBSan … safec++ adds [a]nother layer that we can use
without changing our shipping builds."*<br>
[Martin Webrant](https://github.com/safe-c-project/safe-c/issues/79#issuecomment-7514944132), running `safec++` on his team's C++ codebase

*"safecc uncovered 3 bugs after few hours annotating my code."*<br>
[Zabrane](https://github.com/safe-c-project/safe-c/issues/69#issuecomment-7457656270), running `safecc` on their C code

## Table of contents

- **[Features](#features)**
- **[Motivation](#motivation)**
- **[Overview](#overview)**
- **[How it works](#how-it-works)**
- **[How to try it](#how-to-try-it)**
- **[Comparison](#comparison)**
- **[Related work](#related-work)**
- **[Adopting](#adopting)**
- **[Performance](#performance)**
- **[Evidence](#evidence)**
- **[FAQ](#faq)**
- **[Report a memory safety bug](#report-a-memory-safety-bug)**
- **[Docs](#docs)**

## Features
* ✅ Memory safety checked at compile time
* ✅ Unsafe code marked with `__unsafe`
* ✅ AI-friendly: every error comes with a suggested fix
* ✅ Adopt one file at a time
* ✅ Check-only mode: keep your existing toolchain
* ✅ ABI compatible with C and C++ ([details](#adopting))
* ✅ No run-time checks except bounds checks, as in Rust

## Motivation

C and C++ are not memory safe languages. Lack of safety is increasingly not an option in an AI-driven software development world. Thus, we should make every effort possible to eliminate security vulnerabilities in deterministic, cheap, straightforward ways. Sean Baxter's Safe C++ proposal (P3390, a separate project from this one, no longer being developed) [captures this well](https://safecpp.org/draft.html#the-call-for-memory-safety).

- **Add safety without rewriting in Rust.** C/C++ libraries may be extremely large, entrenched, or risky to port to a different language. Evolve it gradually to a safe form without changing the language. 
- **Prepare for a Rust rewrite.** A side-effect of updating your code to conform to safecc/safec++ is that it expresses more about memory, and makes porting to Rust more mechanical and less risky.
- **Document your ABI.** C headers are still the lingua franca of FFI, but they can't say who frees a pointer, how long a buffer is, or whether it can be null. With Safe C a header can: `_Owned`, `__counted_by(n)` and `_Nullable`.

More questions? See the [FAQ](#faq).

## Overview

Safe C and Safe C++ are built from an opinionated fork of Clang to ensure memory safety at compile time. 

This fork prohibits unsafe standard library functions, adds Clang-specific ownership/lifetime attributes, and additional dataflow analysis. The result is compile errors with suggested safe alternatives. If it compiles, it's safe!

<p align="center">
  <a href="assets/spectrum.svg"><img src="assets/spectrum.svg" alt="Where Safe C and Safe C++ fit: memory safety the compiler enforces against what the language lets you say about memory. C says nothing about owners and checks nothing; C++ has owners but nothing checks them. Adding ownership, borrows, bounds and locks moves C up to Safe C; removing the unsafe parts and adding lifetime annotations moves C++ up to Safe C++. Both land next to Rust: they check the same kinds of bugs, and Rust can still say a little more, such as one borrow outliving another." width="760"></a>
</p>

### C++
C++ is more expressive than C with things like `std::unique_ptr`, RAII, and containers. However it's still possible to have dangling references, use after free, and other memory safety issues. Avoiding these sharp edges relies on careful code authoring.

Safe C++ (`-fsafe-cxx`) accepts only the subset of C++ it can prove safe. It leveragesg existing clang-specific features such as `[[clang::lifetimebound]]` and `[[gsl::Pointer]]`. It also extends them to express how long a borrow
lives where needed (like in a struct that stores references or views) with Clang-specific lifetime attributes
(`[[clang::lifetime_params]]`, `[[clang::lifetime]]`, `[[clang::lifetimes]]`).


### C

Standard C is known to be a low-level language with limited expressiveness. It relies on the author to ensure memory safety and will happily compile use after free, double free, out-of-bounds access, null dereference and data races without warning. 

Safe C adds clang-specific attributes (such as `_Owned`, `_Take` and `_View`) that let the code express ownership. This in turn lets the compiler enforce memory safety guarantees at compile time, without breaking compatibility with standard C and other compilers: `safec.h` defines the attributes away everywhere else.

### Summary
Both approaches are tailored to their respective language, but the result is the same: a sufficiently expressive language with a
sufficiently restrictive compiler to rule out these bugs at compile time.

| | Safe C (`safecc`, `-fsafe-c`) | Safe C++ (`safec++`, `-fsafe-cxx`) |
|---|---|---|
| Ownership | new annotations: `_Owned`, `_Take`, `struct _View`, ... | C++'s own: `std::unique_ptr`, containers, `std::move` |
| What makes it strict | a borrow checker (on ClangIR) and null checks on `_Nullable` | a borrow checker: Clang's lifetime analysis (from Google) in a strict mode, extended with invalidation, overlap and thread rules and lifetime attributes for stored borrows; plus an allowlist of language features and library calls |
| Bounds | Apple's `-fbounds-safety`: proven at compile time, or checked at run time | mostly by construction at compile time: no pointer arithmetic or C arrays, and a range is one container's `begin()`/`end()`; then libc++'s bounded iterators and hardening check what is left at run time |
| What you change | add annotations | mainly keep the file inside the allowed subset (no `new`, pointer arithmetic, unions, ...) |
| Escape hatch | `__unsafe` | `__unsafe` |

## How it works

Safe C and Safe C++ are a fork of Clang with a new flag to turn on strict safety: `-fsafe-c` (`safecc`) and `-fsafe-cxx` (`safec++`). 

For both cases, as many clang memory safety features as possible are enabled and pulled from upstream Clang to build off the excellent work the LLVM community is doing in this space. For additional gaps in safety, this fork adds new compiler-specific annotations as-needed.

### Safe C

C has no way to express which call frees a pointer, how long a borrow lasts or which lock guards data. Safe C adds them as keywords
(macros for attributes, so the file is still C to any other compiler), which the compiler enforces. [Learn more](annotations.md).

Built on:

- Apple's `-fbounds-safety` ([RFC](https://discourse.llvm.org/t/rfc-enforcing-bounds-safety-in-c-fbounds-safety/70854), [docs](https://clang.llvm.org/docs/BoundsSafety.html))
- Clang's [nullability attributes](https://clang.llvm.org/docs/AttributeReference.html#nullability-attributes)
- Clang's [thread safety analysis](https://clang.llvm.org/docs/ThreadSafetyAnalysis.html) ([`guarded_by`](https://clang.llvm.org/docs/AttributeReference.html#guarded-by))
- [`alloc_size`](https://clang.llvm.org/docs/AttributeReference.html#alloc-size), so the length of a buffer an allocator returns is known
- [ClangIR](https://llvm.github.io/clangir/)
- [UBSan](https://clang.llvm.org/docs/UndefinedBehaviorSanitizer.html) in trap mode

<p align="center">
  <a href="assets/safe-c-pieces.svg"><img src="assets/safe-c-pieces.svg" alt="safecc (clang -fsafe-c), by kind of safety, with where each piece comes from. Lifetimes: ClangIR from upstream Clang, plus the fork's _Owned pointers and moves, borrows that end when their owner changes, and _Noescape, _Static and _View. Bounds: Apple's -fbounds-safety, locked on. Undefined behavior: UBSan trap mode and zero-initialized locals from upstream Clang, plus the fork's null checks and its rule that no pointer is made from bytes. Threads: Clang's thread safety analysis (_Guarded_by, _Requires) plus _Send. Across files: the fork's library contracts, 71 refused libc functions, a link check and __unsafe." width="900"></a>
</p>

<p align="center">
  <a href="assets/safe-c-pipeline.svg"><img src="assets/safe-c-pipeline.svg" alt="Safe C compilation flow. 1 parse plain C, the annotations are macros (Clang front end); 2 subset check, unsafe library calls and casts that make pointers are refused (new); 3 ownership check, use after free and double free caught by ownership and borrow rules (ClangIR plus new ownership rules and libc semantics); 4 flow checks: no null dereference, no read before a write, no shared data used without its lock (Clang thread safety analysis plus new null checks). Steps 2 to 4 are where the new compile-time safety guarantees occur. Steps 5 to 7 are optional: check-only mode (-fsyntax-only) stops after step 4 and your own compiler builds the code. 5 hardened build, bounds checks and UB traps compiled in (Apple's -fbounds-safety and UBSan, which cannot be turned off). Link time: 6 link check, files agree on types and contracts (new). Run time: 7 a failed check stops the program at once." width="640"></a>
</p>

### Safe C++

`safec++` (`clang++ -fsafe-cxx`) is an opinionated subset of C++, enforced by the compiler. It allows only verifiably safe things like allowlisted standard library functions, views and iterators, and enforces ownership with a borrow checker. 

The core borrow rules are proven in Lean ([safe-c-lean/SafeCxx](../safe-c-lean/SafeCxx)).

Built on:

- Clang's lifetime analysis from Google ([RFC](https://discourse.llvm.org/t/rfc-intra-procedural-lifetime-analysis-in-clang/86291), [docs](https://clang.llvm.org/docs/LifetimeSafety.html))
- [`[[clang::lifetimebound]]`](https://clang.llvm.org/docs/AttributeReference.html#lifetimebound), [`[[gsl::Owner]]`](https://clang.llvm.org/docs/AttributeReference.html#owner) and [`[[gsl::Pointer]]`](https://clang.llvm.org/docs/AttributeReference.html#pointer)
- [`[[clang::lifetime_capture_by]]`](https://clang.llvm.org/docs/AttributeReference.html#lifetime-capture-by-lifetime-capture-by-this-lifetime-capture-by-global-lifetime-capture-by-unknown) ([RFC](https://discourse.llvm.org/t/rfc-introduce-clang-lifetime-capture-by-x/81371))
- [`noescape`](https://clang.llvm.org/docs/AttributeReference.html#noescape), [`ownership_takes`, `ownership_holds`, `ownership_returns`](https://clang.llvm.org/docs/AttributeReference.html#ownership-holds-ownership-returns-ownership-takes-clang-static-analyzer) and [`unsafe_buffer_usage`](https://clang.llvm.org/docs/AttributeReference.html#unsafe-buffer-usage) (a function marked with it is refused)
- lifetime parameters spelled as in the [lifetime annotations RFC](https://discourse.llvm.org/t/rfc-lifetime-annotations-for-c/61377)
- libc++ hardening ([RFC](https://discourse.llvm.org/t/rfc-hardening-in-libc/73925), [docs](https://libcxx.llvm.org/Hardening.html))
- [UBSan](https://clang.llvm.org/docs/UndefinedBehaviorSanitizer.html) in trap mode
- [API notes](https://clang.llvm.org/docs/APINotes.html) for the standard library

<p align="center">
  <a href="assets/safe-cxx-pieces.svg"><img src="assets/safe-cxx-pieces.svg" alt="safec++ (clang++ -fsafe-cxx), by kind of safety, with where each piece comes from. Lifetimes: Clang lifetime analysis (Google), lifetimebound and gsl::Owner/Pointer from LLVM, plus the fork's strict mode, invalidation and overlap rules, lifetime parameters and use-after-move checks. Bounds: libc++ hardening and bounded iterators, plus no raw addresses, whole-container ranges, locked on. Undefined behavior: UBSan trap mode and zero-initialized locals, plus refused C++ and checks before dereferencing. Threads: libc++ atomics and mutexes, plus owned thread arguments and rules for shared state. Across files: Apple's API notes, plus std annotations, safe:: headers, a link check, and __unsafe as the code to audit." width="900"></a>
</p>

<p align="center">
  <a href="assets/safe-cxx-pipeline.svg"><img src="assets/safe-cxx-pipeline.svg" alt="Safe C++ compilation flow. 1 parse plain C++ (Clang front end); 2 subset check, only a verifiably safe subset of C++ is allowed (new subset rules and std allowlist); 3 borrow check, use after free and dangling references caught by a borrow checker (Google lifetime analysis plus new strict mode and std library semantics); 4 flow checks: no use after std::move, no null dereference, no read before a write, no unsafe sharing between threads (new dataflow rules). Steps 2 to 4 are where the new compile-time safety guarantees occur. Steps 5 to 7 are optional: check-only mode (-fsyntax-only) stops after step 4 and your own compiler builds the code. 5 hardened build, bounds checks and UB traps compiled in (libc++ hardening and UBSan, which cannot be turned off). Link time: 6 link check, files agree on lifetime contracts (new). Run time: 7 a failed check stops the program at once." width="640"></a>
</p>


### The rules, in short

<p align="center">
  <a href="assets/subset-venn.svg"><img src="assets/subset-venn.svg" alt="Venn diagram. Inside ISO C, the green region is Safe C: the checked subset plus annotations like _Owned, _View and __counted_by. The rest of ISO C (pointer casts, unions of pointers, unchecked library calls) is refused. Inside ISO C++, the green region is Safe C++: the checked subset plus a few attributes like lifetimebound and gsl::Pointer. The rest (new, delete, pointer math, unchecked casts, unions) is refused." width="720"></a>
</p>

Safe C ([all the rules](rules.md)):

- A pointer knows how much memory it points at, and every access is in bounds or checked.
- Memory is set before it is read.
- A pointer is only what its type declares. Bytes never become pointers.
- Every block of memory has one owner (`_Owned`), which frees it or hands it on.
- A borrow ends before what it borrows is freed or changed.
- A shared function has the same annotations in every file, or the program doesn't link.
- Shared data is reached only with its lock, and a thread owns what it is given.

Safe C++ ([all the rules](safe-cxx-rules.md)):

- No raw memory: `new`, `delete`, pointer math, unchecked casts and unions are refused.
- A reference, view or iterator can't be used after something moves or frees what it points into.
- Fields and containers hold owning types or checked view classes, not bare references.
- No use after move, and no `*p` on a pointer or optional that may be null without a check.
- Indexing and iterators are bounds checked by hardened libc++.
- No mutable globals. A thread gets only what it owns, and shares data through a locked class, an atomic or a `std::shared_ptr<const T>`.
- Anything the compiler can't check goes in `__unsafe`.

### Verifiable safety means refusing some valid C/C++

C and C++ have evolved for decades from unsafe foundations, with backward compatibility along the way. This necessarily means we will need to restrict use of parts of C/C++ to isolate the safe parts.

The following are refused, unless they are inside an `__unsafe` block or function.

**Banned functions in Safe C**

The first ten, `gets` through `wcscpy`, are refused even inside `__unsafe`, because `-fbounds-safety` removes them. Use `strlcpy`, `strlcat` and `snprintf` instead.

`gets`, `strcpy`, `stpcpy`, `strncpy`, `stpncpy`, `strcat`, `strncat`, `sprintf`, `vsprintf`, `wcscpy`, `strtok`, `strtok_r`, `strsep`, `realpath`, `getwd`, `tmpnam`, `tempnam`, `mktemp`, `asctime`, `ctime`, `localtime`, `setlocale`, `setlogmask`, `mbtowc`, `mblen`, `wctomb`, `rand`, `srand`, `random`, `srandom`, `sranddev`, `drand48`, `lrand48`, `mrand48`, `srand48`, `lgamma`, `lgammaf`, `lgammal`, `hcreate`, `hsearch`, `hdestroy`, `gmtime`, `asctime_r`, `ctime_r`, `putenv`, `setenv`, `unsetenv`, `strxfrm`, `setbuf`, `setvbuf`, `setbuffer`, `gethostbyname`, `gethostbyaddr`, `inet_ntoa`, `getlogin`, `ttyname`, `ptsname`, `swab`, `valloc`, `memccpy`, `vfork`, `brk`, `sbrk`, `freopen`, `localeconv`, `setjmp`, `longjmp`, `atoi`, `atol`, `atoll`

[Learn more](library.md)

**Banned functions and calls in Safe C++**:

`std::destroy`, `std::destroy_at`, `std::destroy_n`, `std::construct_at`, `std::launder`, `std::addressof`, `std::to_address`,
`std::start_lifetime_as`, `std::uninitialized_copy`, `std::uninitialized_fill`, `std::uninitialized_move` (and their `_n` and
`_construct` forms), `allocate`, `deallocate`, `std::get_temporary_buffer`, explicit destructor calls, `std::bit_cast` to or from
a type other than integers, `std::byte`, `float`, `double` or arrays of them, `std::next`, `std::prev` and `std::advance` on unchecked iterators, `data()`, `begin()` and `end()` that
return raw pointers, indexing `std::unique_ptr<T[]>`, and any C or library function given a raw pointer other than a string
literal or `c_str()` (so `memcpy`, `strlen(&c)`, `std::fill_n(v.data(), ...)`).

## How to try it

There are several ways.

**In the browser.** [Try Safe C and Safe C++ in the browser](https://safe-c-project.github.io/playground/): the compiler runs in the page (WebAssembly), and
each example compiles with `-fsafe-c` (or `-fsafe-cxx`) and as plain C (or C++) side by side, with the exact command shown. Safe C++ is checked only, not run.

**Install.** Homebrew (macOS arm64, Linux x86_64 and arm64):

```sh
brew install safe-c-project/tap/safe-c   # first time
brew upgrade safe-c                      # newest release later
safecc --version                         # first line: Safe C <version> (from 0.4.3)
```
**Use the installer**
It unpacks into `~/.safe-c` and links `safecc` and `safec++` into `~/.local/bin`; run it again to upgrade

```sh
curl -fsSL https://raw.githubusercontent.com/safe-c-project/safe-c/main/clang/utils/safe-c/install.sh | sh
```

**Manually download a release**
download `safe-c-<platform>.tar.gz` from
[releases](https://github.com/safe-c-project/safe-c/releases) and run `bin/safecc`.

**Note: You can do analysis only and not compile object files.**  This allows you to keep your existing toolchain. 

For example
```
safecc -fsyntax-only file.c
```
or
```
safec++ -fsyntax-only file.cpp
```
You can run them in CI and keep building with your existing compiler.


## Comparison

| | Safe C / Safe C++ | Rust | Fil-C | C++ | C |
|---|---|---|---|---|---|
| Use after free, double free | compile time | compile time | impossible: a garbage collector owns memory | unchecked (smart pointers help) | unchecked |
| Out of bounds | compile time, or trapped at run time | run time | run time | hardened libc++ checks containers; raw pointers unchecked | unchecked |
| Null dereference | compile time (`_Nullable` checked before use) | compile time (`Option`) | run time | unchecked | unchecked |
| Data races | compile time | compile time (`Send`, `Sync`) | allowed on plain data, cannot break memory | unchecked | unchecked |
| Escape hatch | `__unsafe` | `unsafe` | none | | |
| Runtime | none, stock libc | none | garbage collector, its own libc | none | none |
| Speed | 0.67x to 1.00x of plain C, 0.97x of plain C++ ([performance](#performance)) | about C's | up to about 4x slower | 1x | 1x |
| Existing code | annotate (C), or keep to a subset (C++) | rewrite | compiles mostly unchanged | | |
| Proof | Lean, of a model of each rule | RustBelt, of a model | | none | none |

### Compared to Fil-C

[Fil-C](https://fil-c.org) also makes C and C++ memory safe, but at run time.

- **Fil-C** runs existing code mostly unchanged. A garbage collector is inserted, which checks all pointer access. A violation panics in production instead of corrupting memory. It runs up to about 4x slower, and every library, libc included, must be rebuilt with Fil-C.
- **Safe C and Safe C++** reject these bugs when they compile, so developers find them before users do. Only bounds checks run at run time, and safe files link with any C or C++ code and stock libc. The downside is that you must modify your code to be compliant with this strict compiler.

Fil-C fits a large program you want to run safely without touching it. Safe C fits code you maintain.

### Compared to P3390 (Sean Baxter's Safe C++)

[P3390](https://safecpp.org/draft.html), Sean Baxter's Safe C++ proposal, implemented in his Circle compiler, adds a
new dialect to C++. `-fsafe-cxx` takes the other route: it restricts C++ and changes no meaning.

| | P3390 (Circle) | `-fsafe-cxx` |
|---|---|---|
| Approach | extends C++ with new types and semantics | checks a subset of the C++ you already write (any standard from C++11 to C++23), rejects the rest |
| Borrows | new reference type `T^`, exclusive when mutable | plain `T&`, plus invalidation, overlap and thread rules |
| Lifetimes | lifetime parameters in the syntax | elided or inferred; attributes only where needed:<br>• `[[clang::lifetimebound]]` on a parameter: the result borrows from this argument<br>• `[[clang::lifetimes(return = x)]]` on a function: the result borrows from `x` only<br>• `[[gsl::Owner]]` on a class (the whole type, not a field): it is a container like `std::vector`. A reference or iterator you get from it points into it, and a non-const call on it ends those<br>• `[[gsl::Pointer]]` on a class: it is a handle like `std::string_view`. A variable of this type is checked like a `T&` into whatever it was made from<br>• `[[clang::lifetime_params(a, b)]]` on a view class: names the lifetimes of what it borrows<br>• `[[clang::lifetime(a)]]` on a field: which of those lifetimes this field borrows with |
| Unsafe code | mark each function `safe`; `unsafe` blocks and type qualifier | nothing to mark: every function in a `-fsafe-cxx` file is checked; `__unsafe` on a function or block opts out |
| Also adds | relocation, `choice`/`match`, a new standard library (std2) | no new language features: the standard ones fill these roles (`std::variant` + `std::visit` for choice types, `std::expected` and `std::optional` for results, `std::move` for relocation). A few small `safe::` headers add what std lacks (`safe::join` for scoped threads, `safe::synchronized`) |
| Meaning of accepted code | new semantics (for example `T^`, no implicit mutation); needs Circle | same as ISO C++: it only refuses programs, so what it accepts builds with any compiler |

Every P3390 example, the claims of [Why Safety Profiles Failed](https://www.circle-lang.org/draft-profiles.html) and the std2 tests, run under both:
[p3390-vs-fsafe-cxx](https://github.com/safe-c-project/p3390-vs-fsafe-cxx).

## Related work

- **Safe C++** (Sean Baxter, [P3390](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2024/p3390r0.html),
  [safecpp.org](https://safecpp.org/), implemented in [Circle](https://www.circle-lang.org/)) came first and owns the
  name. It is a separate project, and no longer being developed: in 2025 the committee's safety group voted to
  prioritize Profiles, and Baxter [stopped work on it](https://www.theregister.com/2025/09/16/safe_c_proposal_ditched/). It makes C++ safe by adding to it: borrows (`T^`), lifetime parameters, relocation, `choice`/`match` and a new
  standard library. `-fsafe-cxx` goes the other way: plain C++ only, rejecting what it cannot check.
  [Addition by addition](https://github.com/safe-c-project/p3390-vs-fsafe-cxx).
- **Profiles** (Stroustrup, Sutter) keep all of C++ and warn where they can. `-fsafe-cxx` keeps a subset and
  guarantees it. Stroustrup's [P1962](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2019/p1962r0.pdf)
  names two ways to handle uncertainty in a design: add "improvements" until everybody feels well served, or "cut until
  there is nothing left to cut and all there is left is principled and fundamental". `-fsafe-cxx` takes the second.
  It adds no syntax and cuts C++ down to what can be checked.
- **Clang's lifetime analysis** (Google) is the engine under the Safe C++ borrow checker; Safe C++ runs it in a strict
  mode and adds invalidation, overlap and thread rules.
- **Apple's `-fbounds-safety`** gives Safe C its bounds: `__counted_by`, `__sized_by` and the other bounds
  annotations, proven at compile time where possible and checked at run time otherwise. Safe C adds ownership,
  borrows, nulls and races on top.
- **libc++'s hardening** (Apple, Google) gives Safe C++ its bounds checks, and its bounded iterators carry their range.
  Safe C++ makes the rest of the library's misuse a compile error.
- **Clang's thread-safety analysis** (Google) is what `_Guarded_by` builds on. Safe C makes it a requirement instead of
  a warning.
- **Checked C** (Microsoft Research, [checkedc.org](https://www.checkedc.org/)): C with checked pointer types and bounds
  declarations, and the 3C tool to convert existing code. It showed bounds checking can be added to real C code
  incrementally. Safe C gets bounds from `-fbounds-safety` attributes instead of new pointer types, and adds checks for
  use after free and data races, which Checked C leaves out.
- **Fil-C** and **Rust**: see [Comparison](#comparison).

## Adopting

You can adopt it on your whole codebase, or one file at a time. You can also adopt it on new files or files you change, so it is adopted incrementally on changes you are working on anyway. There is no lock-in since it's the same language. You can even get the errors in one job, and build the code with your current compiler.

| | Safe C | Safe C++ |
|---|---|---|
| Opt a file in | build it with `safecc` (`clang -fsafe-c`) | build it with `safec++` (`clang++ -fsafe-cxx`) |
| Check only, keep your compiler | `safecc -fsyntax-only file.c` in CI | `safec++ -fsyntax-only file.cpp` in CI |
| Opt out a block or function | `__unsafe { }`, or `__unsafe` on the function | same |
| Opt out a header not ported yet | `#pragma clang safe_c legacy` at its top | mark its functions `__unsafe`, or call it only from files built without `-fsafe-cxx` |
| Link with other files | same C ABI as plain C | same ABI, when both sides use the same libc++ settings ([details](safe-cxx.md#abi)) |
| Decide you don't like it | drop the flag; `safec.h` turns Safe C's annotations into nothing for GCC, stock Clang and MSVC (`_Take` needs GNU C) | drop the flag; the file is standard C++, and other compilers ignore the attributes |

More in [Adopting Safe C](adoption.md) (the four levels a file goes through) and [Adopting Safe C++](adoption-cxx.md) (lifetimes on structs that hold views).

## Performance

Most of the checks happen at compile time and add nothing to the binary. The only run-time checks are bounds checks the
compiler can't prove away, plus traps for a few kinds of undefined behavior.

<p align="center">
  <a href="assets/speed-safety.svg"><img src="assets/speed-safety.svg" alt="Memory safety and speed: Python, TypeScript, Java, Go and Fil-C are memory safe but 1.5 to 100 times slower than C; Rust is safe at 1 to 1.2 times; Safe C++ is safe at 1 to 1.08 times and Safe C at 1 to 1.5 times, measured on the ports; C and C++ run at C speed unchecked." width="900"></a>
</p>

**Run time**

| Code | Overhead |
|---|---|
| Check only (`-fsyntax-only` in CI, ship your normal build) | 0% |
| puff | 0% |
| lz4 | 0% with two inner loops in `__unsafe`, 30% to 72% fully checked |
| zlib inflate | 1% to 4% |
| json11 (C++) | 3% |
| zstd decoder | 9% |
| zlib deflate | 25% to 30% |
| stb_image | 49%, or 23% with its 7 hottest functions in `__unsafe` |
| parson | about 49% |

**Compile time**

| | Build (`-O2`) | Check only |
|---|---|---|
| Safe C | +30% to +110% | tens of ms per file |
| Safe C++ | +8% to +10% | +3% to +6% |

Same code, same compiler, with and without the flag, on macOS arm64 (2026-12-02, mean of 5 runs). How each port got
there is in its `PORT.md` in [safe-c-notes/ports](../safe-c-notes/ports).

### Compared to ASan

ASan finds a memory bug at run time, and only if a test actually runs the code path with the bug. It makes the program
about 2x slower and uses a lot more memory, so it's for testing, not for what you ship. It also doesn't catch data
races (that's TSan, which can't run in the same build).

Safe C and Safe C++ reject use after free, double free, null and data races at compile time, on every path, whether
or not a test covers it. The bounds checks stay in the build you ship. ASan is still useful for the `__unsafe` parts.

## Evidence

We've tried hard to break Safe C: fuzzing, NIST's Juliet suite and real CVEs. Every hole we
found is closed and kept as a test, and we can no longer write a program that gets past the compiler with one of these
bugs. If you can, please [report it](https://github.com/safe-c-project/safe-c/issues/new?template=hole.md).

| Test | Result |
|---|---|
| Real CVEs (Magma benchmark), written as Safe C ([tests](../clang/utils/safe-c/cve)) | 21 of 21 bugs blocked, fixed versions run |
| NIST Juliet suite, ported ([notes](../safe-c-notes/juliet.md)) | 8,330 cases, none missed: 645 of 645 rejected at compile time, 7,371 of 7,371 trapped at the bad access |
| Rules proved sound in Lean ([proofs](../safe-c-lean)) | 46 of 46, and each model's "not modeled" list audited against the compiler |
| Real C libraries ported | 11 ([zlib](../safe-c-notes/ports/zlib), [lz4](../safe-c-notes/ports/lz4), [stb_image](../safe-c-notes/ports/stb_image), [parson](../safe-c-notes/ports/parson), [cJSON](../safe-c-notes/ports/cjson), [inih](../safe-c-notes/ports/inih), [jsmn](../safe-c-notes/ports/jsmn), [heatshrink](../safe-c-notes/ports/heatshrink), [lwrb](../safe-c-notes/ports/lwrb), [minmea](../safe-c-notes/ports/minmea), [puff](../safe-c-notes/ports/puff)) pass their own tests with bounds checks on; ownership checking is not turned on for them yet |
| Real C++ libraries ported | [json11](../clang/utils/safe-cxx/ports/json11) (4.3% of lines changed) passes its own tests; [argparse](../clang/utils/safe-cxx/ports/argparse) (25% changed, 4 `__unsafe` functions) gives identical output, and the port found 172 real hazards in it |
| Larger ports, each in its own repo with the whole port as one PR | Safe C: [zstd](https://github.com/safe-c-project/zstd-safe) ([diff](https://github.com/safe-c-project/zstd-safe/pull/1)), [md4c](https://github.com/safe-c-project/md4c-safe) ([diff](https://github.com/safe-c-project/md4c-safe/pull/1)), [littlefs](https://github.com/safe-c-project/littlefs-safe-c) ([diff](https://github.com/safe-c-project/littlefs-safe-c/pull/1)), [lz4](https://github.com/safe-c-project/lz4-safe-c) ([diff](https://github.com/safe-c-project/lz4-safe-c/pull/1)). Safe C++: [RE2](https://github.com/safe-c-project/re2-safe) ([diff](https://github.com/safe-c-project/re2-safe/pull/1)), [LevelDB](https://github.com/safe-c-project/leveldb-safe) ([diff](https://github.com/safe-c-project/leveldb-safe/pull/1)), [yaml-cpp](https://github.com/safe-c-project/yaml-cpp-safe) ([diff](https://github.com/safe-c-project/yaml-cpp-safe/pull/1)), [{fmt}](https://github.com/safe-c-project/fmt-safe) ([diff](https://github.com/safe-c-project/fmt-safe/pull/1)), [ninja](https://github.com/safe-c-project/ninja-safe) ([diff](https://github.com/safe-c-project/ninja-safe/pull/1)), [cxxopts](https://github.com/safe-c-project/cxxopts-safe) ([diff](https://github.com/safe-c-project/cxxopts-safe/pull/1)) |
| Safe C++ proposal (P3390) | 173 examples from the proposal, *Why Safety Profiles Failed* and the std2 tests: no memory error accepted ([comparison](https://github.com/safe-c-project/p3390-vs-fsafe-cxx)) |

Safe C++: the core borrow rules are proved in Lean ([safe-c-lean/SafeCxx](../safe-c-lean/SafeCxx)), every hole found by its rounds and by the API generator is closed and kept as a test, and a generated gate checks the compiler against those rules on every change (about 8,500 programs: argument and value overlap, every way libc++ stores a view into a container, and each standard algorithm call against a checked loop doing the same work) (see [Safe C++](#safe-c-1) above).

## FAQ

### Doesn't `std::unique_ptr` make C++ memory safe?
It makes one owner free its memory exactly once. It does nothing for everything that borrows: a reference, iterator or
`std::string_view` can still outlive what it points into, `p.get()` hands out a raw pointer anyone can keep, a
moved-from `unique_ptr` is null, and `v[i]` is not bounds checked. Those are the bugs Safe C++ rejects.

All three of these compile with no warnings under `clang++ -Wall -Wextra`. Under `-fsafe-cxx` each one is an error:

```cpp
void grow(std::vector<std::unique_ptr<int>> &v) {
  int &first = *v[0];
  v.erase(v.begin());   // frees what first points to
  first = 3;            // use after free
}

int moved(std::unique_ptr<int> p) {
  auto q = std::move(p);
  return *p;            // p is null now
}

std::string_view label(const std::unique_ptr<std::string> &p) { return *p; }
std::string_view dangling() {
  return label(std::make_unique<std::string>(std::string("hi")));  // the string is freed at the semicolon
}
```

### Does this add anything over sanitizers?
Sanitizers find a bug only on the paths your tests run, and they slow the program too much to ship with. Safe C checks
every path at compile time, before the program runs. They work well together: keep running ASan and TSan on code
that is not yet under `-fsafe-c` or `-fsafe-cxx`, and inside `__unsafe` blocks.

### Does this add anything over clang-tidy or the Clang static analyzer?
Yes. clang-tidy and the Clang static analyzer find patterns that are often bugs. The static analyzer follows each path
separately and inlines calls, so its running time can grow as O(2^n). It stops at a fixed limit, and whatever it didn't reach is
silently skipped. Safe C checks each function on its own against the signatures of what it calls, and merges paths
where they meet (30 `if`s in a row: about 60 steps instead of 2^30, about a billion paths). It also has ownership,
lifetime and bounds annotations the analyzers don't. Anything it can't prove safe stays an error instead of being
silently skipped, so a file that compiles under `-fsafe-c` or `-fsafe-cxx` doesn't have these bugs outside its
`__unsafe` blocks.

### What about model checkers like CBMC and ESBMC?
Bounded model checkers unroll loops up to a fixed bound and hand the whole program to a SAT or SMT solver. Up to that
bound they are exact, and they can check more than memory safety (your own assertions, overflow). Past the bound they
say nothing, and the running time grows quickly with program size and bound, so they're used on small, critical code. Safe C
checks one function at a time with no bound, so it scales to large codebases, but only for code written in its subset.
They work well together: Safe C for the whole codebase, a model checker for the parts where you need more than memory
safety.

### Can I write my own vector or other container?
Yes. Write it in a header included with `-isystem` and mark it `[[gsl::Owner]]` (or `[[gsl::Pointer]]` for a view). The
header is trusted like `std::vector`, so inside it you can use raw pointers and `new`, including the `unique_ptr<T[]>`
or raw buffer a vector needs. Checked code can't index those, which is why a container lives in a trusted header. All the
code that uses your container is checked: holding a reference into it across a `push` is still an error. Your own
`operator[]` has to check bounds. This also works with no C++ standard library at all (`-nostdinc++`). See
[Your own containers](safe-cxx-rules.md#your-own-containers).

### Why a Clang fork, and not a clang-tidy check or a plugin?
A few parts have to live in the compiler:

- Safe C adds type qualifiers (`_Owned`, `_View`). Only the compiler's type checker can add those; clang-tidy, the
  static analyzer and plugins run on code that was already type checked.
- The checks build on analyses that already live in the compiler (lifetime safety, thread safety, `-fbounds-safety`),
  extended in this fork.
- Safe C's ownership checker runs on [ClangIR](https://llvm.github.io/clangir/), an intermediate form inside the
  compiler that clang-tidy and plugins don't work on.
- Bounds are checked at run time, so the checks have to be inserted when the code is generated.

A plugin could do part of Safe C++, which adds no new syntax, but it has to be built for the exact Clang version it
runs in.

### How is this different from Fil-C?
[Fil-C](https://fil-c.org) runs existing C and C++ unchanged and makes it safe at run time, with a garbage collector
and checked pointers, which makes it slower and uses more memory. Safe C has you annotate (C) or stay inside a subset (C++), and
in return checks at compile time with no garbage collector. [More](#compared-to-fil-c).

### How is this different from P3390 (Sean Baxter's Safe C++)?
In short, P3390 adds to the language to achieve safety, while `-fsafe-cxx` restricts the language to achieve
verifiable safety. See [Compared to P3390](#compared-to-p3390-sean-baxters-safe-c).

### How is this different from Carbon?
[Carbon](https://github.com/carbon-language/carbon-lang) is a new language from Google meant to replace C++, with
two-way interop so a codebase can move over one file at a time. Memory safety is planned for Carbon, checked at compile
time the way Rust does it, but the design isn't finished and Carbon says it isn't ready for use yet. Safe C and Safe C++
keep your code in C and C++, and the checks work today.

### How much of a port is new annotations?
Most of what a port adds is plain C or C++ that the compiler verifies as safe: no annotations, no trusted code. "Upstream lines" is the size of the library files the port changed, before the port; "Lines changed" counts every new or edited line, and the shares are of those; "Net" is how much the files grew. From a grep over each port's diff from upstream (tests left out).

**C++:** mostly rewritten into standard C++ the checker accepts (spans, indexes, `unique_ptr`, `string_view`).

| Port | Upstream lines | Lines changed | Net | Plain C++, verified safe | Lifetime annotations | `_Nullable` | `__unsafe` (trusted) |
|---|---|---|---|---|---|---|---|
| re2 | 24,471 | 6,486 | +667 | **98%** | 0.6% | <0.1% | 1.6% |
| leveldb | 6,913 | 3,123 | +1,117 | **95%** | 1.2% | 0% | 3.6% |
| yaml-cpp | 6,749 | 1,630 | +178 | **98%** | 0.7% | 0.2% | 1.5% |

**C:** more annotations, because C has no type that carries a length, so buffers get bounds annotations.

| Port | Upstream lines | Lines changed | Net | Plain C, verified safe | Bounds (`__counted_by`) | Ownership (`_Owned`, `_Take`) | Borrow and null | `__unsafe` (trusted) |
|---|---|---|---|---|---|---|---|---|
| littlefs | 6,550 | 1,283 | +738 | **95%** | 1.2% | 1.7% | 0.7% | 1.7% |
| lz4 | 18,304 | 3,166 | −256 | **84%** | 11.7% | 1.0% | 0.2% | 3.2% |
| sqlite | 171,327 | 10,477 | +5,965 | **82%** | 12.7% | 0.5% | 1.2% | 3.6% |
| zstd | 19,834 | 1,475 | +498 | **63%** | 34.0% | 0.3% | 0.3% | 2.2% |

### Isn't `std::sort(first, last)` impossible to check?
In [Why Safety Profiles Failed](https://www.circle-lang.org/draft-profiles.html), Sean Baxter argues there's no realistic static
analysis that can check a call to `std::sort`: both iterators must come from the same container, be in order, and not
dangle, and none of that is in the types. So in his proposal `sort` has to be marked with a new `unsafe` keyword. For
any two iterators he's right. We don't try to check any two iterators. We only allow the
forms we can prove and refuse the rest:

- Both ends have to be `v.begin(), v.end()` of the same container, or you pass the whole range: `std::ranges::sort(v)`.
  `std::sort(v1.begin(), v2.end())` and `std::sort(v.end(), v.begin())` are compile errors.
- Dangling is the borrow checker's job. An iterator borrows its container, so `push_back` between taking the iterators
  and calling `sort` is a compile error.
- Your own templates that take an iterator pair get the same rule.

The downside is that a template that forwards its own `first, last` to `std::sort` is refused, even if every caller is fine.
Pass the range instead. Examples with compiler output: [different containers](https://github.com/safe-c-project/p3390-vs-fsafe-cxx/tree/main/profiles-claims/01-sort-mixed-containers),
[reversed](https://github.com/safe-c-project/p3390-vs-fsafe-cxx/tree/main/profiles-claims/02-sort-reversed), [dangling](https://github.com/safe-c-project/p3390-vs-fsafe-cxx/tree/main/profiles-claims/03-sort-dangling), [templates](https://github.com/safe-c-project/p3390-vs-fsafe-cxx/tree/main/profiles-claims/04-template-checked-from-body).

### How does Safe C/C++ enforce exclusivity and catch aliasing bugs?
Aliasing is when the same memory can be reached two ways. After `int &r = v[0];`, `r` and `v[0]` refer to the same `int`.
That alone is fine. Writing `v[0] = 7` changes what `r` reads, and `r` still points at a live `int`.

It becomes a memory bug when one of them frees, moves or destroys the memory the other points into. `v.push_back(3)` may
move `v`'s elements to a bigger buffer and free the old one, so `r` now points at freed memory and `r = 5` corrupts
the heap. The same happens with `v.clear()`, `p.reset()` on a `unique_ptr`, or `opt = std::nullopt`.

Rust's answer is exclusivity: while a mutable reference exists, nothing else may use that memory. Safe C++ gets the
same guarantee from five rules that need no new reference type. Each one below is shown next to the Rust program
that does the same job, with both compilers' real output.

#### 1. A borrow ends when its source may be freed or moved

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
let mut v = vec![1, 2];
let r = &mut v[0];
v[1] = 7;
v.push(3);
*r = 5;
// error[E0499]: cannot borrow `v` as
// mutable more than once at a time
// (at v[1] = 7)
```

</td><td>

```cpp
std::vector<int> v = {1, 2};
int &r = v[0];
v[1] = 7;        // ok: can't move the buffer
v.push_back(3);  // may free what r points into
r = 5;
// error: 'r' points into 'v', which a later
// call may move or free before 'r' is used
```

</td></tr>
</table>

Rust ends the borrow at any other use of `v`. Safe C++ ends it only at an operation that may free, move or destroy
what it points into: a non-const method on the object, or passing the object by non-const reference or pointer. A
const call ends nothing, and a field you didn't pass is untouched (`f(s.w)` leaves `s.v[0]` alone). A borrow is a
reference, pointer, iterator or view, tracked by path: a variable, then fields, then elements (`s.v[0]`).

Why that's enough: the only way a borrow can dangle is if its memory goes away. Writing an `int` through `v[1]` can't
make memory go away, so allowing it can't cause a memory error. Rust also refuses it to rule out data races. Safe C++
has separate thread rules for those (rule 4).

#### 2. A borrow returned from a call is tied to its arguments

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
fn first<'a>(v: &'a mut Vec<i32>)
    -> &'a mut i32 { &mut v[0] }

let r = first(&mut v);
v.push(2);
*r = 5;
// error[E0499]: cannot borrow `v` as
// mutable more than once at a time
```

</td><td>

```cpp
int &first(std::vector<int> &v
           [[clang::lifetimebound]]) {
  return v[0];
}
int &r = first(v);
v.push_back(2);
r = 5;
// error: 'r' points into 'v', which a later
// call may move or free before 'r' is used
```

</td></tr>
</table>

Rust needs `'a` in every such signature. In Safe C++, a function whose body is in the same file has it worked out
from the body. For a declaration with no body, the result is assumed to borrow from every reference argument, which
can refuse valid code but never accepts a dangling one. `[[clang::lifetimebound]]` narrows it, like `'a` does.

Why that's enough: after the call, the caller tracks the result as a borrow of those arguments, so rule 1 applies to
it in the caller as if it had been written there.

#### 3. At a call, arguments can't overlap a mutable one

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
fn f(x: &mut i32, vec: &mut Vec<i32>);

f(&mut vec[0], &mut vec);
// error[E0499]: cannot borrow `vec` as
// mutable more than once at a time
```

</td><td>

```cpp
void f(int &x, std::vector<int> &vec);

f(vec[0], vec);
// error: an argument that overlaps a mutable
// reference argument is not allowed in
// Safe C++; pass the object once, or copy
// what the call needs first
```

</td></tr>
</table>

Each function is checked on its own, so inside `f` the compiler assumes `x` and `vec` are separate and lets `f` grow
`vec` while using `x`. Every caller is then checked to keep that promise. This is the one place Safe C++ enforces
exclusivity, and it gives the same answers as Rust at a call:

| Code | Safe C++ | Rust |
|---|---|---|
| `g(x, x)`: two mutable references to one `int` | error | error |
| `h(x, x)`: a const and a mutable reference to one `int` | error | error |
| `c(x, x)`: two const references | ok | ok |
| `k(s, s.a)`: the whole struct, and one of its fields as mutable | error | error |
| `g(s.a, s.b)`: two different fields | ok | ok |
| `g(v[0], v[1])`: two elements of one array | error | error |
| `int &r = v[0]; v[1] = 7; r = 5;`: not a call | ok | error |

The array rows give the same answers for `std::vector`. A container of views counts as everything its elements
borrow, and a value can't hold two views where one can write into what the other covers (a `std::vector` holding
`std::span<Node>` over `r` and over `r[0].children`). Read-only views (`std::span<const T>`, `std::string_view`) may
overlap.

Why that's enough: inside a callee, rules 1 and 2 are only sound if its parameters don't secretly share memory. Rule
3 is what makes that true, at the one place two paths to the same memory can meet.

#### 4. No other way into your object

Rule 3 only works if a function can't reach your object some way other than its arguments. So the other ways are
closed:

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
static mut COUNTER: i32 = 0;
COUNTER += 1;
// error[E0133]: use of mutable static
// is unsafe

struct Holder<'a> { s: &'a str }
```

</td><td>

```cpp
int counter;
// error: a mutable global or static variable
// is not allowed in Safe C++
std::atomic<int> hits;   // ok

// a view class: constructor and methods
// say what it borrows
class [[gsl::Pointer]] Holder { ... };
```

</td></tr>
</table>

- Mutable globals and statics are refused, except `std::atomic` numbers, bools and enums.
- Raw pointer and reference fields are refused. A view class declares its lifetimes and is tracked as a borrow
  itself, like a Rust struct with a lifetime parameter.
- An object shared through `std::shared_ptr` can't be changed (use `std::shared_ptr<const T>`), where Rust needs
  `Rc<RefCell<T>>`.
- A thread gets only what it owns, or one exclusive borrow each through `safe::join`.

Why that's enough: a borrow can now live in only three places: a local in the function being checked, a return value tied to
its arguments (rule 2), or a view object that is itself a tracked borrow. None of them lets memory be reached
unseen.

#### 5. Functions the library calls back into

<table>
<tr><th>Rust</th><th>Safe C++</th></tr>
<tr><td>

```rust
vs.iter().zip(vs.iter())
  .all(|(a, b)| { a[0] = b[0]; true })
// error[E0594]: cannot assign to `a[_]`,
// which is behind a `&` reference
```

</td><td>

```cpp
bool cmp(std::span<int> a,
         std::span<int> b) {
  a[0] = b[0]; return true;
}
std::equal(vs.begin(), vs.end(),
           vs.begin(), vs.end(), cmp);
// error: a function taking writable
// references handed to a library function
// is not allowed in Safe C++; the library
// may pass the same object twice
```

</td></tr>
</table>

When `std::sort` or `std::equal` calls your function, there is no checked call site, so rule 3 can't apply. Instead,
a lambda or function passed to an algorithm, and operators like `<`, `==` and `=`, follow one contract:
- its reference and view parameters may be the same object;
- where the library stores its result back over an argument (`std::transform` in place, `std::accumulate`), the
  result can't borrow from the arguments;
- a `mutable` one keeps no view or iterator from one call to the next.

With `std::span<const int>` parameters, `cmp` compiles.

#### Why the rules add up

It's induction over calls. Each function is checked assuming its caller kept its promises: arguments don't overlap
where one can write, and borrows stay alive for the call. Every call is checked to keep those promises (rule 3), the
library's calls are covered by the callback contract (rule 5), and there's no other way in (rule 4). The Lean model
in `safe-c-lean/` proves this composition across calls for the modeled rules.

What Safe C++ gives up is valid code that needs precise lifetimes, such as a class holding two borrows that die at
different times. That needs `[[clang::lifetime_params]]` or a rewrite. Two mutable references to the same `int`
(`int &a = v[0]; int &b = v[0];`) are allowed, since writing an `int` can't free anything. It can still be a logic
bug, as in any C++. Clang doesn't assume C++ references don't alias, so it can't miscompile it.

Safe C uses the same idea, written in terms of owners. Any pointer that isn't `_Owned` is a borrow, and freeing or
replacing what an object owns ends every borrow into it. At a call, two arguments can't reach the same owner if the
call may change one:

```c
struct Buf { int *_Owned _Nullable data; };
void grow(struct Buf *b, int *x);

grow(b, b->data);
// error: two arguments of 'grow' reach the same owner and it may change one; make that parameter 'const', or pass a copy
```

Safe C also refuses `restrict`, since it declares that nothing else reaches the memory and nothing checks it.

These rules are modeled in Lean in [safe-c-lean](../safe-c-lean) (Safe C++ in `SafeCxx`), with a proof that a program
they accept never uses memory that was freed or moved. The model was written from the rules, not from the compiler source, so it
doesn't prove the compiler implements them.

### What's the difference between the borrow checker and lifetimes?
They answer two different questions about a reference, pointer, iterator or view.

Lifetimes ask if the thing it points to lives long enough. Returning a reference to a local, or keeping a
`std::string_view` of a temporary string, is an error because the target dies first.

```cpp
std::string_view name() { std::string s = load(); return s; }
// error: stack memory associated with local variable 's' is returned
```

The borrow checker checks whether the target is changed while it's borrowed. The target is still alive, but a call on it
like `push_back` may reallocate or free the memory the reference points into, so using the reference after that call is an error.

```cpp
std::vector<int> v = {1, 2, 3};
int &r = v[0];
v.push_back(4);   // may reallocate v's buffer
r = 5;
// error: 'r' points into 'v', which a later call may move or free before 'r' is used
```

A reference to the whole object is fine across the call. `const std::string &c = s; s += "x";` leaves `c` valid, but
`std::string_view c = s; s += "x";` is an error, because the view points into the string's buffer.

Both run inside a function with no annotations, on Clang's [lifetime analysis](https://github.com/llvm/llvm-project/tree/main/clang/lib/Analysis/LifetimeSafety).
Across a function call the compiler needs to know what a returned reference borrows from. The default is the same as
Rust's lifetime elision, where a method's returned reference borrows from the object it's called on. When that's wrong
you say so with `[[clang::lifetimebound]]` on the parameter it borrows from, or `[[clang::lifetime_params]]` for a
struct that holds a view. In the ports that's about 1% of the changed lines.

### What needs annotations and what doesn't?
Most code needs none. You only annotate a class that stores a borrow, or a function whose body the compiler can't see
when you want a looser contract than the safe default.

| What you write | Annotation |
|---|---|
| Borrows inside one function (`int &r = v[0]; v.push_back(1);`) | none |
| Returning a reference to a local, or keeping a view of a temporary | none |
| A method that returns a reference into its object (`int &get()`) | none, it borrows from the object |
| A function defined in the same file | none, the compiler works out from the body what the result points into |
| A function declared in a header, with its body in another file | none: the result is treated as pointing into every reference parameter. Add `[[clang::lifetimebound]]` to the ones it really points into, and you can change the others while holding it |
| The standard library | none, it's already annotated |
| A class that holds one view | `[[gsl::Pointer]]` |
| A struct that holds several borrows with different lifetimes | `[[clang::lifetime_params]]` |
| Your own container library | `[[gsl::Owner]]` |

`[[clang::lifetimebound]]` on a parameter means the return value points into that parameter. For a function declared
in a header:

```cpp
const std::string &pick(const std::string &a, const std::string &b [[clang::lifetimebound]]);

const std::string &r = pick(a, b);
a += "z";   // ok: r doesn't point into a
b += "z";
// error: 'r' points into 'b', which a later call may move or free before 'r' is used
```

Without the annotation, both lines are errors.

A class that stores a view is marked `[[gsl::Pointer]]`, and its constructor says what it borrows. The compiler then
tracks it like a `std::string_view`:

```cpp
struct [[gsl::Pointer]] Cursor {
  std::span<int> s;
  Cursor(std::vector<int> &v [[clang::lifetimebound]]) : s(v) {}
  int first() const { return s[0]; }
};

Cursor c(v);
v.push_back(1);
return c.first();
// error: 'c' points into 'v', which a later call may move or free before 'c' is used
```

A struct with several borrows that can die at different times uses `[[clang::lifetime_params]]` to name each one
(see [Lifetimes](adoption-cxx.md#lifetimes)). Without either annotation, the field is refused.

### How does it work?
See [How it works](#how-it-works).

### Does my code still build with GCC, MSVC or a stock Clang?
Yes. Safe C's annotations are macros from `safec.h` that compile to nothing elsewhere, and Safe C++ code is standard
C++. [Adopting](#adopting).

## Report a memory safety bug

Found one? [Report it with the memory safety bug template](https://github.com/safe-c-project/safe-c/issues/new?template=hole.md).

## Docs

Safe C:

- [Rules](rules.md): what Safe C accepts and refuses
- [Annotations](annotations.md): `_Owned`, `_View`, `__counted_by`, `_Nullable` and the rest, and what each one means
- [Library functions](library.md): which libc calls are refused and what to use instead
- [Library types](types.md): telling the compiler who frees what in a library you don't control
- [Adopting Safe C](adoption.md)

Safe C++:

- [Rules](safe-cxx-rules.md): what Safe C++ refuses and what to write instead
- [Annotations](adoption-cxx.md#lifetimes): `[[gsl::Pointer]]`, `[[clang::lifetimebound]]`, `[[clang::lifetime_params]]`, and what each one means
- [Library functions](safe-cxx-rules.md#support-headers-safe-cxx-std): the `safe::` headers to use where a std or C call is refused
- [Library types](safe-cxx-rules.md#your-own-containers): `[[gsl::Owner]]`, telling the compiler which classes own memory in a library you don't control
- [Adopting Safe C++](adoption-cxx.md)

Both:

- [Building](building.md): release packages, Homebrew, building from source, and what each flag turns on

Apache License v2.0 with LLVM Exceptions, like LLVM.
