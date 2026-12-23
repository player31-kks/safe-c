# Working on Safe C with an agent

Safe C is a fork of Clang (LLVM) with one flag, `-fsafe-c`: C that does not compile, or stops at run time, if it could use memory
after freeing it, run off a buffer, follow a null pointer or read the wrong union member. A second flag, `-fsafe-cxx` (`safec++`),
does the same for a subset of C++20. Read [README.md](README.md) first, then [safe-c-docs/rules.md](safe-c-docs/rules.md) (the rules),
[safe-c-docs/safe-cxx.md](safe-c-docs/safe-cxx.md) (Safe C++) and [safe-c-docs/later.md](safe-c-docs/later.md) (what waits).

This file is for anyone pointing an agent at the repo. It says what is in scope, where the code is, and how a change is judged.
A change is judged by the gates below.

## What matters, in order

1. **Soundness.** A program the compiler accepts must not have a memory error the rules claim to stop. A change that makes the
   compiler accept something it rejected before is the riskiest change there is.
2. **Error messages.** Each error says what is wrong and what to write instead.
3. **Cost.** Run time 0 to 7% on small programs, and 0.58x to 0.97x of plain C's speed on ported libraries (see the README); a change must not make it worse.

## Scope

| In scope | Out of scope |
|---|---|
| Fixing a hole (a program accepted with a memory error) | New language features or annotations without a real program that needs them: we keep the language to the minimum set ([rules.md](safe-c-docs/rules.md)) |
| Fixing a compiler crash | Anything in [later.md](safe-c-docs/later.md), unless a maintainer opens an issue for it |
| Better error messages | Threads beyond `_Guarded_by` |
| Wrappers in `safe-c-std` (no `__unsafe` inside) | |
| Annotations for glibc and musl headers | Rewriting libc |
| Porting a small C library (see `safe-c-notes/ports`) | Changing upstream Clang behaviour outside `-fsafe-c` and `-fsafe-cxx` |
| Lean proofs of rules that exist (`safe-c-lean`) | Making tests pass by editing what they expect |
| Safe C++ (`-fsafe-cxx`): holes, crashes, false positives on real code, error messages, ports (`clang/utils/safe-cxx/ports`) | |
| The browser playground (`playground/`) | |
| Docs, when they say what the compiler does | |

A language change (a new annotation, a rule that accepts more code) starts as an issue and waits for a maintainer. An agent never decides one.

Every annotation and rule has to pass four tests:

| Test | Meaning |
|---|---|
| Consistent | It means the same thing on a field, parameter, result, local and global, in C and C++. |
| Composable | Annotations combine, and the result means exactly both. A pair never needs its own annotation. |
| Not redundant | There is one way to say each fact. |
| Clear | One sentence explains it, it serves one of the 11 rules in [memory-safety.md](safe-c-docs/memory-safety.md), and it has no hidden exceptions. |

## Where the code is

| Path | What |
|---|---|
| `clang/lib/Sema/SemaSafeC.cpp` | Type-level rules (bounds, null, casts, unions, library functions), and the table of every Safe C error message |
| `clang/lib/Sema/SafeCState.h` | Per-file state for those rules |
| `clang/lib/Sema/SemaSafeCTags.cpp` | Tagged unions (`_Tagged_by`, `_When`): which member a read may use |
| `clang/lib/CIR/FrontendAction/SafeCOwnership.cpp` | Ownership: use after free, double free, leaks, borrows, on ClangIR |
| `clang/lib/CIR/FrontendAction/SafeCOwnershipRules.h` | The ownership checks on declarations (annotations, library contracts), used by `SafeCOwnership.cpp` |
| `clang/lib/Headers/safec.h` | The annotations (`_Owned`, `_Nullable`, ...); `safe-c-std/safec.h` is a copy for other compilers and must stay identical |
| `safe-c-std/` | Safe library headers (`text.h`, `vec.h`, `json.h`, ...), programs written with them, misuse tests |
| `safe-c-lean/` | Lean 4 model of the rules and its soundness theorem (`SafeC/`; Safe C++ in `SafeCxx/`) |
| `clang/lib/Sema/SemaSafeCXX.cpp` | Safe C++: banned constructs, null, threads (use after move is in `SemaSafeCXXMove.cpp`); lifetimes come from Clang's lifetime analysis (`clang/lib/Analysis/LifetimeSafety`) |
| `clang/utils/safe-cxx/` | Safe C++ gate (`spike/`: `bad/`, `good/`, `trap/` programs) and ports |
| `clang/test/*/safe-c-*` | lit tests, one per rule |
| `clang/utils/safe-c/` | The gates: corpus, holes, CVE replay, libc check, docs check; `ref-flags` is the ASan build every hole judge compares against |

New Safe C errors go in the table in `SemaSafeC.cpp` and are issued with `S.SafeCDiag(Loc, "key")`. Do not add Safe C diagnostics to
`DiagnosticSemaKinds.td` or state to `Sema.h`: an edit there rebuilds most of Clang (10 minutes) where a table entry takes seconds.
New Safe C++ errors go in `clang/include/clang/Sema/SafeCXXErrors.def` and are issued with `refuse(S, Loc, Rule::Name)`; run
`bun clang/utils/safe-cxx/gen-errors.ts` afterwards. Each code needs a program in `clang/utils/safe-cxx/spike/bad` that is refused with it.

## Build

```sh
cmake -G Ninja -S llvm -B build.noindex -DCMAKE_BUILD_TYPE=Release -DLLVM_ENABLE_ASSERTIONS=ON \
  -DLLVM_ENABLE_PROJECTS=clang -DCLANG_ENABLE_CIR=ON -DLLVM_TARGETS_TO_BUILD="AArch64;X86"
ninja -C build.noindex clang opt FileCheck count not split-file   # llvm-lit is in build.noindex/bin already; two lit tests run opt
```

`-DCLANG_ENABLE_CIR=ON` is required: without it there is no ownership checker. The first build takes an hour or more; after that,
a change to `SemaSafeC.cpp` or `SafeCOwnership.cpp` rebuilds in under a minute. macOS (arm64) with Apple's SDK is where everything
is developed; Linux (glibc) runs the corpus natively in CI, with libc contracts from `clang/lib/Headers/safec-libc.apinotes`.

## The gates

```sh
clang/utils/safe-c/check-all.sh          # every gate, one line each
clang/utils/safe-c/check-all.sh lit corpus   # just these
```

| Gate | What it proves |
|---|---|
| `lit` | Each rule's tests: the errors are exactly the expected ones |
| `corpus` | About 10,000 programs written to break Safe C. Fails if the compiler newly **accepts** a program and ASan finds a memory error in it (a hole), if it newly accepts one not signed off in `corpus/accepted.txt`, or if it crashes on a new one |
| `holes` | Every hole found so far stays closed |
| `cve` | 21 real bugs from the Magma benchmark (23 programs) stay blocked, and 10 nginx CVEs of 2026 do what `cve/nginx/expect.txt` says; the fixed versions still compile and run; fails if fewer programs ran |
| `libc` | What each C99 library function is allowed to do |
| `misuse` | Wrong uses of the `safe-c-std` headers are rejected |
| `docs` | Every example in the docs gives the error it shows, word for word, the generated tables are current, and every Safe C++ error code has a refused program |
| `ports` | Ported libraries build and pass their own tests |
| `headers` | The two copies of `safec.h` match |
| `lean` | The Lean model builds, every file is imported, and no proof is skipped (`sorry`, `axiom`, ...) |
| `races` | Thread programs Safe C accepts show no data race under ThreadSanitizer, and racy ones are rejected (and do race when built as plain C) |
| `fuzz` | 200 generated programs on fixed seeds: none accepted with a memory error, and enough accepted that the run proves something |
| `types` | Programs using `safe-c-types/` build against the library's own headers and run (or stop where they say they stop) |
| `std` | Programs using `safe-c-std/` build and pass their own checks |
| `everyday` | Ordinary programs changed the smallest way Safe C accepts (`clang/utils/safe-c/everyday`) still build and run |
| `migrate` | `safec-migrate` on each fixture in `clang/utils/safe-c/migrate/tests` writes exactly its `.golden` file, which still builds as plain C |
| `cxx` | Safe C++: every `bad/` program is valid C++ that `-fsafe-cxx` rejects, `good/` and the ports compile, `trap/` stops at run time |
| `respell` | Safe C++: each `bad/` program rewritten into equivalent spellings (operator by name, derived class, same-type cast, ...) is still refused; no hole, no compiler crash |
| `cxxlink` | Safe C++ files that disagree about a declaration fail to link or stop at startup |
| `cxxconform` | Generated Safe C++ programs that pass two borrows get the verdict of the rule proved in `safe-c-lean/SafeCxx` |
| `effects` | A std member noted as keeping references valid does so under ASan |
| `kinds` | Every statement and expression kind of Clang has a decision in `SafeCXXKinds.def` |
| `cxxbounds` | A `__bounds_proven` Safe C++ function has no bounds trap left at `-O2` |
| `cxxjudge`, `p4415` | The hole judges still call a known race and error a hole; the cases of the P4415 report give their recorded errors |
| `glibc`, `musl`, `picolibc`, `linux` | The corpus against other libcs' headers (`libc-headers.sh`), and natively on Linux under ASan; CI runs `linux` |

Run the narrowest gate while you work (one lit test: `build.noindex/bin/llvm-lit -v clang/test/Sema/safe-c-union.c`), and every
gate before you open a pull request.

For a change that accepts more code, also run `bun clang/utils/safe-c/corpus/check.ts --audit` (about 10 minutes): it builds
every accepted program with Safe C and ASan and must report no holes. It needs an ASan runtime whose ABI matches the fork
(Homebrew's LLVM, or `ASAN_LINK=path/to/clang`).

## Rules for a change

These exist because a gate that can be edited cannot be trusted.

- **Every new rejection has a lit test that fails on the compiler before your change.** Show both runs in the pull request.
- **Never change what a test expects in the same change as the checker**, unless the pull request explains each changed line.
- **Never edit `corpus/verdicts.txt` or `corpus/accepted.txt` by hand.** `check.ts --update` rewrites verdicts only when nothing
  was newly accepted. Newly accepted programs are signed off by a maintainer in `accepted.txt`.
- **A change that accepts more code needs a reason it is sound**: a Lean proof, or an argument in the pull request plus a corpus
  run. Expect it to be reviewed slowly.
- **Do not weaken a gate.** Changes to `.github/`, `clang/utils/safe-c/`, `safe-c-lean/` and `safe-c-docs/rules.md` are reviewed
  by a maintainer (CODEOWNERS).
- **Small pull requests**, one problem each. Say which gates you ran and paste their lines from `check-all.sh`.

## Finding work

- Issues labelled **`agent-ready`** have a description of done and the gate that shows it.
- **Crashes:** `corpus/check.ts` lists programs that crash the compiler. Each is a bug; fix one, add a lit test.
- **Holes:** write a program that `-fsafe-c` accepts and that has a memory error under ASan. Put it in an issue with the ASan
  output. A confirmed hole becomes a test in `clang/utils/safe-c/holes`. This is the most useful work there is.
