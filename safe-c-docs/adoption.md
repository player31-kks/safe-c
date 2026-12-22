# Adopting Safe C

> This page is for C. For C++ see [Adopting Safe C++](adoption-cxx.md).

[Back to the README](../README.md)

| | |
|---|---|
| Opt a file in | build it with `safecc` (`clang -fsafe-c`) |
| Check only, keep your compiler | `safecc -fsyntax-only file.c` in CI |
| Opt out a block or function | `__unsafe { }`, or `__unsafe` on the function |
| Opt out a header not ported yet | `#pragma clang safe_c legacy` at its top |
| Link with other files | same C ABI as plain C |
| Decide you don't like it | drop the flag; `safec.h` turns Safe C's annotations into nothing for GCC, stock Clang and MSVC (`_Take` needs GNU C) |

Clang's own annotations (`_Nullable`, `__counted_by`, `_Guarded_by`, `_Noescape`) keep working in any Clang; only Safe C's (`_Owned`, `_Take`, `_View`, ...) depend on this project. Run-time bounds checks need a Safe C build (`safecc`). [Which annotations are which](status.md#which-annotations-mean-something-without-safe-c).

## Same code, any compiler

Safe C does not lock you in. Every annotation comes from one header, `safec.h`:

- **With the Safe C compiler** and `-fsafe-c`, the annotations are checked and the
  safety rules are enforced.
- **With GCC or any Clang** (Xcode's, a stock one), `safec.h` defines every annotation
  as nothing, or as the plain GNU C it stands for. The same source compiles as ordinary
  C, without the checks. `_Take` needs GNU C (a statement expression): it does not build on MSVC.
- **Stock Clang and `-Wnullability-completeness`.** Once a header has one `_Nullable`, stock Clang warns about
  every other pointer in it that has no nullability. Wrap the header in `#pragma clang assume_nonnull begin` and
  `#pragma clang assume_nonnull end`: the unmarked pointers become `_Nonnull`, which is what Safe C assumes anyway,
  and Safe C accepts the pragma.

`safec.h` is a single file with no dependencies. The Safe C compiler ships it; for other
compilers, copy [`clang/lib/Headers/safec.h`](../clang/lib/Headers/safec.h) into your project
(Apache 2.0 with LLVM exceptions, like the rest of LLVM). `-fsafe-c`
includes it automatically.

## Adopting Safe C, one file at a time

Nobody annotates a whole codebase at once. Safe C is adopted per file, and the code
builds and ships at every step.

- **Start as a checker.** `safecc -fsyntax-only file.c` checks a file without producing any output files, so it can run in CI
  while the build keeps using your current compiler. Every compile-time rule is enforced this way; the run-time
  bounds checks come only from building with `safecc` ([status](status.md#you-do-not-have-to-build-with-it)). Add
  `-fsafe-c-bounds=proven` and there are none to lose: every index is proven at compile time too.
- **The unit is a file.** `-fsafe-c` is a per-file flag. Safe files and plain C files link
  together unchanged: same ABI.
- **Four levels per file:**

  | Level | What it means | What you get |
  |---|---|---|
  | 0. Plain C | untouched | builds as before |
  | 1. Annotated interface | the header has `_Nullable`, `__counted_by`, ... | every safe caller is checked against it |
  | 2. Safe, with `__unsafe` | `-fsafe-c`, the hard spots wrapped in `__unsafe` | everything outside those blocks is checked |
  | 3. Fully checked | `-fsafe-c`, no `__unsafe` | every rule is checked |

  Ownership can be left off for a file that is not ready: `-mllvm -safe-c-ownership=false`.

- **Calling code that is not safe yet.** Put `#pragma clang safe_c legacy` at the top of
  a header that is not ready. Safe C then treats it like a system header: its code is not
  checked and its declarations are trusted. The trust boundary is one searchable line per
  header, not one `__unsafe` per call, and `-Rsafe-c-unsafe` lists every legacy header in
  a build. The pragma is an error in the file being compiled (that file is always
  checked), and outside Safe C it does nothing. `#pragma clang system_header` in a user
  file is rejected, so this is the only way to declare one. Not yet done: requiring
  legacy declarations' pointers to be checked before use (today they are trusted as
  declared).
- **Order:** code that handles untrusted input first (parsers, decoders, protocol
  handlers), where most memory-safety CVEs are; leaf utilities next; the core last.
- **Tooling** (planned): an annotator that proposes annotations from inference and
  compiler fix-its, each one checked by the compiler; a report of each file's level and
  `__unsafe` count; and a CI ratchet, so a file that reaches level 2 never goes back.

## What to write instead

| Instead of | Write |
|---|---|
| a `*_free` function that might miss a field | `_Empties` on its parameter: the compiler checks it leaves every owning field empty |
| a pointer per node, freed one by one | one array of nodes (`VEC`) and indexes into it |
| `char *` with a length somewhere else | `struct str` to look at text, `struct text` to own it |
| setting a pointer and then its length | `_Set(p, n, new_p, new_n)`, both at once |
| a union and a comment saying which member | `_Tagged_by(kind)`, and `_When(...)` on each member |
| a pointer that may be null, and hoping | `_Nullable`: the compiler makes you check |
| a parameter you only read | `const`: nothing it points to changes in the call |
| returning `int` and hoping it is checked | the same `int` with `__attribute__((warn_unused_result))`: dropping it is an error |

[Seven programs](../safe-c-std/programs) are written this way.

## Callbacks that take a `void *user`

Many C libraries hand your callback a `void *` that you passed in (inih's `ini_parse`, `qsort_r`,
`sqlite3_exec`). The callback casts it back to its own struct. A `void *` can point at anything, so Safe C
accepts that cast only when it can see every place the callback gets its `void *` from. Declare the
library function with `__attribute__((callback(cb, user)))` (Clang's attribute: `cb` is called with
`user`, `__` for each of its other arguments) in your types file, and write the callback `static`:

```c
typedef int (*handler)(void *user, const char *section, const char *name, const char *value);
int ini_parse(const char *filename, handler h _Noescape, void *user)
    __attribute__((callback(h, user, __, __, __)));

struct cfg { int v; const char *_Static _Nullable name; };
static int on_value(void *user, const char *section, const char *name, const char *value) {
  struct cfg *c = (struct cfg *)user;
  c->v++;
  (void)section; (void)name; (void)value;
  return 1;
}
int main(void) { struct cfg c = {0, 0}; return ini_parse("test.ini", on_value, &c) < 0; }
```

The cast is accepted when the callback is `static`, does nothing else with its `void *`, and every use of
its address is the callback of such a call (or a direct call) that passes a `struct cfg *` (qualifiers
too) as `user`. Otherwise it is refused, with a note saying which use broke the pairing. The call is
read as running `on_value` with `c`, so a pointer into what `c` owns, taken before the call, is not used
after it (the callback may have freed it).

Reading the attribute: the first name is the callback parameter, then one entry per argument the callback
takes, in order. A parameter name means that parameter is passed straight through; `__` means a value the
library makes itself. Clang checks the names exist and the count matches the callback's parameters, and Safe
C checks `user` is a `void *` that lands in a `void *` slot.

`_Noescape` on the callback parameter says the library calls it only before returning. Without it, the
library may keep the callback and call it later, when a local `c` may be gone: then `user` must be a
global that is not `_Thread_local`.

**How Safe C knows the library only hands `user` to the callback.** The attribute promises that the
library does nothing with `user` except pass it to `cb`: it never reads it or writes it. Normally Safe C
refuses to pass a struct holding pointers as a `void *`, because the callee could write any bytes into it
and forge a pointer. With the attribute, it relies on the promise, and how much that promise is worth
depends on where the library comes from:

- **The library is compiled with Safe C:** the promise is checked. Its body may only pass `user` to `cb`:

  ```c
  int run(int (*_Noescape cb)(void *user, int x), void *user)
      __attribute__((callback(cb, user, __)));

  int run(int (*_Noescape cb)(void *user, int x), void *user) {
    struct cfg *c = (struct cfg *)user;   // error: 'run' is declared to call 'cb' with 'user',
    c->v = 7;                             //   so 'user' is only passed to 'cb' ...
    return cb(user, 42);
  }
  ```

  The link step keeps it honest: a Safe C file that declares `run` must be linked with a Safe C definition
  that has the same attribute, so a plain C `run` that writes into `user` does not link.
- **The library is plain C** (OpenSSL, sqlite, an unported inih): it is declared in a types file, and the
  promise is trusted like every other declaration there. That file is the one place to audit.

For a library whose types file does not declare the attribute, or a callback that cannot be `static`,
use two one-line `__unsafe` functions, one for each direction, so the unchecked part is two lines you can
audit:

```c
typedef int (*cb_t)(void *user);
int run(cb_t cb, void *user);

struct cfg { int v; const char *_Static _Nullable name; };
__unsafe static void *cfg_to_user(struct cfg *c) { return c; }
__unsafe static struct cfg *cfg_from_user(void *user) { return user; }

int my_cb(void *user) { struct cfg *c = cfg_from_user(user); return c->v; }
int main(void) { struct cfg c = {1, 0}; return run(my_cb, cfg_to_user(&c)); }
```

The promise is that every call that passes `cfg_to_user(&c)` goes to a callback that uses
`cfg_from_user`. If the struct has no pointers, only the second helper is needed. inih's tests do this
in `user_value()` ([inih port](../safe-c-notes/ports/inih/PORT.md)). The checker does not see what such a
callback does to `c`: nginx's CVE-2026-141135 was missed this way until its handshake wrapper was declared
with `callback(cb, arg)`.

## Why a fork and not a set of flags

Even where Clang has a feature, a set of flags does not give a guarantee:

- **Pieces are missing.** Bounds-carrying pointers are only in Apple's fork. Flow-sensitive
  null checking, ownership and `__unsafe` are only in this one.
- **Most of it is warnings.** Any of them can be turned off with `-Wno-...` or a pragma.
  Under `-fsafe-c` they are errors that no flag or pragma can lower.
- **Flags can be dropped.** One missing flag in one build file silently removes a check.
  `-fsafe-c` rejects the flags that would weaken it (`-fno-bounds-safety` and so on).
- **The defaults are wrong.** Upstream, an unannotated pointer means "unknown".
  Under `-fsafe-c` it means non-null and exactly one element, so forgetting an
  annotation is a compile error, not a hole. The exception is code you choose to trust:
  system headers, `-isystem` directories and headers marked legacy.
- **The escape hatch must be visible.** The only way out is `__unsafe { }` in the
  source, where a reviewer can see and search for it.

## Standards and portability

The C standard committee is unlikely to adopt any of this soon, and it does not need to.
Compiler extensions are how C has always moved: GNU C, `__attribute__`, Apple's blocks,
Microsoft's SAL. Safe C code stays portable through `safec.h` (see [Same code, any
compiler](#same-code-any-compiler)).

The code is still C. It compiles with the normal C ABI and links with any C library.

## Plain C libraries

A C library nobody checked is not safe to call, and Safe C does not try to make it so. Put its header in a `-isystem` directory and call it from a small
function marked `__unsafe`, which is responsible for what it passes.
