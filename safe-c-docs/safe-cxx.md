# Safe C++: a guide for testers

`safec++` (`clang++ -fsafe-cxx`) accepts a subset of C++20 in which use after free, out-of-bounds access, use after
move, overlapping mutable arguments and data races cannot happen. We want people to try it on real
files and tell us two things: code it accepts that is not safe (a hole), and safe code it refuses for no good reason (a
false positive).

More:

- [What is refused, and what to write instead](safe-cxx-rules.md), and the `safe::` headers that fill the gaps
- [Trusted code](safe-cxx-trusted.md): `__unsafe`, and trusting your own container library
- [Every annotation](annotations.md#c-1): the attributes and API notes keys Safe C++ reads, with an example each
- [Adopting Safe C++](adoption-cxx.md)

## Trying it

`brew install safe-c-project/tap/safe-c` installs `safec++` beside `safecc` ([building](building.md)).

```sh
safec++ -fsyntax-only foo.cpp      # check only
safec++ foo.cpp -o foo             # build
```

Safe C++ needs libc++: its bounds checks are libc++'s hardening, which libstdc++ and MSVC's library do not have, so a file that
includes another standard library is refused. `safec++` uses libc++ (the macOS default; bundled in the Linux packages);
with plain `clang++ -fsafe-cxx`, add `-stdlib=libc++`.

For x64 Windows, download `safe-cxx-windows-x64.zip` from the [release page](https://github.com/safe-c-project/safe-c/releases).
Extract it, then run `bin\safec++.cmd foo.cpp` from an x64 Visual Studio developer shell
with the Windows SDK installed. This package checks code only (`-fsyntax-only`) against the included
libc++ headers; it does not build programs. A program built afterwards with MSVC and its standard library gets the
compile-time checks but not libc++'s run-time bounds checks, so an out-of-bounds index there is not stopped. For the
full guarantee, build with `safec++` on Linux or macOS.
To build the checker package locally from the same shell, install CMake, Ninja and Python, then run:

```powershell
pwsh -NoProfile -File clang/utils/safe-cxx/package-windows.ps1 -BuildRoot C:\path\to\build
```

Use a short build path. The script runs two smoke checks and leaves the staged files in the build
root's `package` directory.

Safe C++ works file by file. A Safe C++ file can include ordinary headers and link with ordinary C++; only the file
compiled with `-fsafe-cxx` is held to the rules. Code in system headers is not checked, the way Rust trusts the `unsafe` inside its
standard library, but checked code may call into it only where someone vouched for the API: the standard library
(hardened libc++), a listed C function at global scope, a class its author marked `[[gsl::Owner]]`, `[[gsl::Pointer]]`
(or `SafeCXXKind` in API notes) or `class __unsafe`, or a function or method declared `__unsafe`. Including a header
through `-isystem` does not by itself make its classes or functions callable.
A checked file may use a function or variable defined in another file only if that definition was also compiled with
`-fsafe-cxx` and declared the same way there, or its declaration is `__unsafe` (its author vouches for it). "The same
way" covers the type (the return type and an array's bound included), the lifetime contract (`[[clang::lifetimebound]]`,
`[[clang::lifetimes]]`) and the layout of the user classes the type names. Otherwise the link fails with an undefined
`__safecxx_defined_without_safe_cxx_or_differently.<name>.<hash>` symbol naming it. Inline functions and templates are
defined in every file that uses them and the linker keeps one body; if two files' bodies differ (a macro), the program
stops at startup. Within one file, every declaration of a function must state the same `[[clang::lifetimes]]`, and every
declaration of a class the same `[[clang::lifetime_params]]`. Not yet covered: a virtual call on a class whose methods
are defined in an unchecked file goes through its vtable and is not checked at link time.

## The model

Ownership uses the syntax C++ already has. [How Safe C/C++ achieves temporal and spatial memory safety](memory-safety.md) shows each borrow rule next to Rust and why they add up.

- **Owners**: values, `std::unique_ptr`, containers, `std::string`, `std::optional`, `std::variant`, `std::function`,
  `std::any`.
- **Borrows**: references, raw pointers, `std::string_view`, `std::span`, iterators, and classes marked
  `[[gsl::Pointer]]` (view classes).
- **Moves**: `std::move`. A moved-from local cannot be used until it is assigned again.

The borrow checker follows every borrow to its owner:

- A borrow may not outlive its owner.
- A borrow into a container ends when anything changes that container. This includes `push_back`, `erase`, assignment,
  and any call that takes the container by non-const reference.
- Two arguments to one call may not overlap if either can be written. `f(v, v[0])` with `v` taken by non-const reference is
  refused, and so is `std::swap(v[i], v[j])` (two elements of one vector); swap them with
  `std::iter_swap(v.begin() + i, v.begin() + j)`, whose iterators are bounds-checked.

Bounds are checked at run time by hardened libc++, and a failed check stops the program at once. It is the
production standard library, not a debug mode: Google runs it across its servers at an average 0.30% cost
([Google Security Blog](https://security.googleblog.com/2024/11/retrofitting-spatial-safety-to-hundreds.html)). Signed integer
overflow, division by zero and a shift by too much stop the program too; unsigned arithmetic wraps, as in standard C++.
Reading a local before it is written, falling off the end of a non-void function, and an operation the compiler can see
is undefined (dividing by a constant zero, shifting by a constant too large, dereferencing a null constant) are errors;
in an `__unsafe` function they stay warnings.

## ABI

Safe C++ builds with libc++'s bounded iterators, which carry the range they belong to, so `*(v.begin() + 100)` stops
the program instead of reading past the end. That makes a standard iterator larger than in a plain libc++ build.
Functions that take or return iterators are named differently, so a mismatch is a link error. A struct holding an
iterator, from a header shared by a Safe C++ file and a plain file, has a different size in each, with no error: build
code that passes such structs between the two with the same bounded-iterator settings (`_LIBCPP_ABI_BOUNDED_ITERATORS`
and its `_IN_OPTIONAL`, `_IN_STD_ARRAY`, `_IN_STRING` and `_IN_VECTOR` forms, which `-fsafe-cxx` defines). Containers,
`std::string` and other types without iterator members are unaffected.

Plain files do not need libc++'s hardening mode. libc++ puts the mode in the names of its inline functions, so a plain
file's unchecked copy of `vector::operator[]` never replaces the checked one a Safe C++ file calls. Turning hardening on
in plain files only adds checks to code that is not checked anyway: in the RE2 port it made the unchecked NFA 1.47
times slower than upstream; without it, 1.04.

## Evidence so far

| | json11 | argparse | markus (outside port) |
|---|---|---|---|
| Size | about 1,000 lines | about 2,700 lines | about 9,000 lines |
| Lines changed | 4.3% | 25% | about 40% (ported by its author with a local model) |
| `__unsafe` functions | 4 | 4 | 0 |
| Behaviour | its own tests pass | identical output on 43 command lines | its 727 tests pass |
| Port notes | [PORT.md](../clang/utils/safe-cxx/ports/json11/PORT.md) | [PORT.md](../clang/utils/safe-cxx/ports/argparse/PORT.md) | [the author's write-up](https://cristianadam.eu/20261217/porting-markus-to-safe-cpp/) |

markus is a Markdown library whose author ported it on his own.

The 19 adversarial dangling and use-after-free cases from [P4415R0](https://wg21.link/p4415r0) (the C++ Profiles
implementation report) run as a gate ([cases and results](../clang/utils/safe-cxx/p4415/README.md)). 18 are refused at
compile time: 16 by the rule about the bug, and 2 because `new` is not allowed. The 19th holds a reference into a
`std::map` across an insert, which keeps references valid, so it compiles and runs clean under AddressSanitizer.

The argparse port turned up 172 real hazards in upstream argparse. Examples:

- `store_into` keeps a reference to the caller's variable.
- Mutually exclusive groups are returned by reference into a vector that the next group reallocates.
- Views dangle after `set_prefix_chars`.

Its false positives are being fixed one class at a time.

How it is tested:

- **The spike gate** (`clang/utils/safe-cxx/spike/run.sh`): programs that must be refused, accepted, or
  stopped at run time. Every error code has at least one program refused with it, and the docs check fails when a new
  code doesn't. The ports must also keep compiling.
- **An API generator** (`clang/utils/safe-cxx/gen`): programs generated from the library's members.
- **A Lean model** of the core borrow rules ([safe-c-lean/SafeCxx](../safe-c-lean/SafeCxx)).
- **Blind attack rounds**: each round writes programs meant to get a memory error or race past the checker, judged
  against ASan and TSan (`clang/utils/safe-cxx/holes/judge.sh`, `race-judge.sh`). Every hole found has been closed. Most
  new holes come from rules recently relaxed to cut false positives, so each relaxation gets its own round.

## Reporting

For a hole: the smallest program that the checker accepts and that ASan, UBSan or TSan reports when built with plain
`clang++`. Running `judge.sh hole.cpp` checks both halves.

For a false positive: the smallest program, the error text, and why it is safe. Say what you had to write instead. A
false positive with an easy rewrite is a minor annoyance; one that forces `__unsafe` matters most.
