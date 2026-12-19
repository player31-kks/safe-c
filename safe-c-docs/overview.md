# Overview

> This page is for C. For C++ see the [Safe C++ guide](safe-cxx.md).

The long version of the README: what the code looks like, the results, the standard library, how to adopt it, and the limits.

A fork of Clang with one flag, `-fsafe-c`, opted into one file at a time. What it cannot show is safe does not compile, or stops at
run time instead of corrupting memory. The annotations come from one header, `safec.h`, and mean nothing to other compilers: the same file
is C99, and the ABI does not change.

It does not make every C program safe. Its rules are proved sound in Lean; the compiler is tested against them, not proved: see [Limits](#limits).

**Try it:** [in the browser](https://safe-c-project.github.io/play/), or `brew install safe-c-project/tap/safe-c` and then `safecc file.c` ([more](#get-started)).

## The same bug in C, Rust and Safe C

A small text editor ([Safe C](../safe-c-std/programs/edit.c)), written three times, with the same mistake in each: on Enter, keep
the old line's indent by reading the document through a view taken before the insert. The insert can move the text.

**C** compiles it with no warning, and it edits the wrong bytes:

```c
struct str doc = text_str(&e->doc);
...
case '\n':
  replace(e, e->cursor, 0, STR("\n"));
  size_t was = line_start(doc, e->cursor - 1);
  if (doc.len > 0 && doc.p[was] == '\t')
    replace(e, e->cursor, 0, STR("\t"));
```

```
$ clang -Wall -Wextra edit.c        # no output
$ clang -fsanitize=address edit.c && ./a.out
ERROR: AddressSanitizer: heap-use-after-free
```

**Rust** rejects it:

```rust
let doc = &e.doc;
replace(e, e.cursor, 0, b"\n");
if !doc.is_empty() && doc[line_start(doc, e.cursor - 1)] == b'\t' {
```

```
error[E0502]: cannot borrow `*e` as mutable because it is also borrowed as immutable
420 |     let doc = &e.doc;
    |               ------ immutable borrow occurs here
421 |     replace(e, e.cursor, 0, b"\n");
    |     ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^ mutable borrow occurs here
422 |     if !doc.is_empty() && doc[line_start(doc, e.cursor - 1)] == b'\t' {
    |         --- immutable borrow later used here
```

**Safe C** rejects the C code as it is, for the same reason Rust does:

```
$ safecc edit.c
edit.c:336:18: error: 'doc.p' is passed to 'line_start' after the call to 'replace' on line 335
  336 |     size_t was = line_start(doc, e->cursor - 1);
edit.c:287:20: note: 'doc.p' points into what 'e' owns from here
  287 |   struct str doc = text_str(&e->doc);
edit.c:335:5: note: 'replace' may change what 'e' owns, which can move or free what 'doc.p' points to
  335 |     replace(e, e->cursor, 0, STR("\n"));
edit.c:336:18: note: get 'doc.p' again from 'e' after the call
```

The Safe C editor is 361 lines, the C one 465, the Rust one 454. No lifetimes are written: `replace` takes `struct editor *e`,
and that is enough to know it may change what `e` owns.

## What it looks like

```c
#include "json.h"
#include "file.h"

int main(void) {
  struct text in = {0};
  struct json j = {0};
  if (file_read("people.json", &in) != 0 || !json_parse(&j, text_str(&in), NULL)) {
    json_free(&j);
    text_free(&in);
    return 1;
  }
  for (size_t p = json_first(&j, 0); p; p = json_at(&j, p).next) {
    struct str name = json_text(&j, json_get(&j, p, STR("name")));
    str_write(name, "\n", stdout);
  }
  json_free(&j);
  text_free(&in);
}
```

No annotations at all: they are in the headers. What goes wrong is an error:

```c
struct str name = json_text(j, 1);
(void)json_parse(j, text, NULL);
return name.p[0];
// error: 'name.p' is used after the call to 'json_parse' on line 4

struct json_value v = json_at(j, json_get(j, person, STR("age")));
return v.number;
// error: reading 'number' needs the tag 'kind' known to be JSON_NUMBER here, or the
// union's bytes could be another member's; check it first (as in 'if (x.kind == JSON_NUMBER)'
// or 'case JSON_NUMBER:')
```

## Real bugs

Bugs from [Magma](https://hexhive.epfl.ch/magma/), a benchmark of real CVEs in libpng, libtiff, libsndfile, libxml2, sqlite and
OpenSSL, picked by rule and rewritten in Safe C by hand ([how](../clang/utils/safe-c/cve/README.md)):

| Kind | Blocked | When | Stock Clang `-Wall -Wextra` |
|---|---|---|---|
| Use after free (every one in the sample) | 4 of 4 | compile time | no warning |
| Out of bounds, null, type confusion, divide by zero | 17 of 17 | 3 at compile time, 14 stop at run time | no warning |

The fixed version of each is accepted and runs. They are reductions of a few lines, not the libraries.

## The style

Seven programs were written this way: `wc`, `uniq`, `comm`, `sort` and `tsort` from [sbase](https://core.suckless.org/sbase/), a JSON
parser and a [text editor](../safe-c-std/programs/edit.c) ([all of them](../safe-c-std/programs)). The tools print what the originals print on 4,200 random inputs, the JSON
parser agrees with JavaScript's on 3,987 documents, and the editor with a model on 17,467 keys. Only the editor has unsafe code: three
small functions around the terminal.

| Instead of | Write |
|---|---|
| hoping every `malloc` is freed | nothing: an owner never freed, returned or handed on is an error, and so is freeing a struct before what its fields own |
| a `*_free` function that might miss a field | `_Empties` on its parameter: the compiler checks it leaves every owning field empty |
| a pointer per node, freed one by one | one array of nodes and indexes into it (`VEC`): one thing to free |
| `char *` with a length somewhere else | `struct str` to look at text, `struct text` to own it |
| setting a pointer and then its length | `_Set(p, n, new_p, new_n)`, both at once |
| a union and a comment saying which member | `_Tagged_by(kind)` and `_When(...)` on each member |
| a pointer that may be null, and hoping | `_Nullable`, and the compiler makes you check |
| a parameter you only read | `const`: then nothing it points to changes in the call |
| returning `int` for success and hoping it is checked | the same `int`, marked `__attribute__((warn_unused_result))`: dropping it is an error |

## The standard library

Not rewritten. The compiler has a contract for what each C function frees, keeps and returns. Of 118 C99 functions, 98 are checked as they are
and 20 are errors that name a replacement (`clang/utils/safe-c/libc/check.sh`).

[The 47 functions that are errors, and what to use instead.](library.md)

Where C has no safe way to do something, small headers in [safe-c-std](../safe-c-std) do it, with no unsafe code inside except `thread.h`, whose five trusted functions wrap pthreads (proved against a Lean model, THREADIMPL.md), and `arena.h`, whose allocator, reset and free are trusted, along with the one line in `arena_str` and in `ARENA_REFS` that sets a const length in a fresh block:

| Header | For | Instead of |
|---|---|---|
| [`text.h`](../safe-c-std/text.h) | `str` and `text`: split, trim, compare, numbers, lines | `strtok`, `strchr`, `atoi`, `getline` |
| [`vec.h`](../safe-c-std/vec.h) | a growing array, once per type (`#define VEC_NAME`, `VEC_TYPE`); of owners too (`VEC_OWNED`), such as strings from `strdup`; `_reserve` makes room for a known count in one allocation | `realloc` by hand |
| `vec.h` `_resize` | exactly n elements, the new ones zero | `calloc` plus a length by hand |
| `vec.h` `VEC_VIEW` | a local pointer and count over a vector for a hot loop: checked once where it is made, then each index only against the count, so the loop vectorizes; a borrow of the vector | indexing through the struct every time |
| [`map.h`](../safe-c-std/map.h) | text to plain data | hash tables by hand |
| [`vstream.h`](../safe-c-std/vstream.h) | variants of different sizes packed in one byte array, each at its own size; payloads are copied in and out by a cursor, never pointed into | a tagged union padded to its largest member |
| [`file.h`](../safe-c-std/file.h) | read a whole file; replace one all at once | `fread` loops, half-written files |
| [`args.h`](../safe-c-std/args.h) | options in `argv` | indexing `argv` |
| [`json.h`](../safe-c-std/json.h) | JSON, kept by index | trees of pointers |
| [`pool.h`](../safe-c-std/pool.h) | handles that know when they are stale | pointers between nodes of a graph |
| [`arena.h`](../safe-c-std/arena.h) | a bump arena: blocks (`_In_pool`) that stay put while more are allocated and all end at `arena_reset` or `arena_free` | one `malloc` per tree node, or a pool by hand |
| `arena.h` `arena_str` | a copy of some bytes in the arena with its length, which a node can point to | a pointer and length into a buffer that must outlive the nodes |
| `arena.h` `ARENA_REFS` | a growing array of pointers to blocks, itself a block of the same arena: growth copies into a bigger block and the old one stays valid until reset | a vector of pointers that dangle when the arena resets |
| [`thread.h`](../safe-c-std/thread.h) | threads, once per job type: spawn moves an owned job in, join waits; `struct mutex` for `_Guarded_by` | `pthread_create` with a `void *` |
| [`result.h`](../safe-c-std/result.h) | optional, if you want Rust-style results: `RESULT`, `OK`, `ERR`, `TRY`; the value cannot be read before `ok` is checked | an `int` code and an out-pointer (the other headers use those) |

## Get started

Install the prebuilt compiler (macOS arm64, Linux x86_64), or [try it in the browser](https://safe-c-project.github.io/play/):

```sh
brew install safe-c-project/tap/safe-c
# or, without Homebrew:
curl -fsSL https://raw.githubusercontent.com/safe-c-project/safe-c/main/clang/utils/safe-c/install.sh | sh
safecc hello.c    # clang -fsafe-c, with safe-c-std and (on macOS) the SDK set up
```

To see it first: [try/](../try) has small programs with one bug each, and the command to compile them.


1. **Install or build the compiler** ([building](building.md)), then compile one file: `safecc parser.c`. Start with the
   file that reads untrusted input.
2. **Fix what it reports.** Errors say what is wrong and what to write.
3. **The annotations you meet first:**

   | Write | When |
   |---|---|
   | `_Nullable` | the pointer may be null |
   | `__counted_by(n)` | the pointer has a length, `n` |
   | `_Owned` | whoever holds it must free it |
   | `_Take(place)` | move an owner out of a field, leaving null; `(void)_Take(p)` lets it go on purpose |
   | `_View` | a struct that borrows, kept on the stack |

4. **Not ready to fix a spot?** `__unsafe { }` around it, or `#pragma clang safe_c legacy` at the top of a header. A plain C
   library is called through a [types file](types.md), or from a small `__unsafe` function whose signature states who
   frees what. An `__unsafe { }` block is not enough: it lifts every rule except ownership.
5. **Still building with gcc, MSVC or plain clang?** Copy [safe-c-std/safec.h](../safe-c-std/safec.h) into the project and
   `#include "safec.h"` in each file. Other compilers see the annotations as nothing. Under `-fsafe-c` the compiler's own copy
   comes first, so an outdated copy in the project doesn't change anything.

Every annotation: [annotations](annotations.md). Every rule: [rules](rules.md) (the minimum set; ideas wait in
[later](later.md)).

## Limits

| | |
|---|---|
| **Rules proved, compiler tested** | all 46 rules are proved sound in Lean 4, in small models that each leave things out (listed in COVERAGE-2026-11-30*.md) ([safe-c-lean](../safe-c-lean)); that clang follows them is tested, not proved, as with Rust (RustBelt proves a model of Rust, not rustc) |
| **Tested from outside** | twenty rounds of test programs written only from these docs, by AI agents that never saw the compiler's source (no outside person has reviewed it yet). Memory: 34, 32, 33 and 19 root causes in the first four rounds, then 1, 1, 3 and 1 in rounds five to eight, and none in round nine (196 programs; one compiler crash on code it rejects), all on 2026-11-30. The last holes were `(p + k)->f` without a range check and `alloc_size` functions promising more than they allocate. Threads: eleven rounds, between 7 and 26 races each, 17 in the last: not falling yet. All are fixed, and the programs (1,329 of them) are gates that run on every change. Round nine is the first to come back clean; one clean round is not proof |
| **Fuzzed** | 20,000 random programs (2026-11-30): of the 3,169 Safe C accepted, none had a memory error at run time; 13,215 it rejected had one, which ASan confirmed; 3,616 it rejected had none (correct code it cannot show is safe). The generator is ours, so it varies only shapes we thought of |
| **Library contracts are trusted** | a types file declares what a C library function frees and how far it reads; nothing can check that against the library's compiled code, the same as Rust's `extern` blocks or TypeScript's `.d.ts` files. Every such file carries `#pragma clang safe_c types`, so they are easy to find and review |
| **Threads** | a thread gets a job it owns, with no borrows in it ([`thread.h`](../safe-c-std/thread.h)); shared data is reached only under its `_Guarded_by` lock; a global any thread could change is `_Thread_local`, `_Atomic`, guarded, `const` or `__unsafe`; the `races` gate runs accepted thread programs under ThreadSanitizer and checks racy ones are rejected; `thread.h`'s spawn, join and mutex are proved in Lean to be memory safe and to do what the threads model assumes, given POSIX threads ([THREADIMPL.md](../safe-c-lean/THREADIMPL.md)) |
| **Containers** | `vec.h` holds owners (`VEC_OWNED`); `map.h` holds plain data |
| **Heap contents** | `malloc` and `realloc` return zeroed bytes; a block another library allocated (`strdup` in libc) can still bring a few stale bytes of slack through a `realloc` |
| **Platform** | macOS (arm64) with Apple's SDK; Linux builds, but glibc's headers have no annotations |
| **Speed** | 0% to 7% run time on the programs above, against the same code in plain Clang; ported libraries from 0.58x to 1.28x |

Ported libraries: jsmn, inih, parson, puff (zlib's reference inflate) and cJSON with ownership on (cJSON's references are not sound), lz4 and zlib (inflate and deflate, [PORT.md](../safe-c-notes/ports/zlib/PORT.md)) without. Calling an unported library: [the FFmpeg demo](../safe-c-notes/demos/ffmpeg), which decodes video through stock FFmpeg with about 80 lines of types in four files and two trusted functions, and stops six common FFmpeg mistakes. Every open item:
[open issues](../safe-c-notes/review-2026-11-23.md), and `clang/utils/safe-c/holes`.

## Juliet

<!-- generated:summary -->
**None missed** among the cases that build after porting. On a ported copy of NIST's Juliet suite, 8,330 of 11,522 cases in 10 bug classes (those whose fixed version builds after porting):

| Bugs | Caught | When |
|---|---|---|
| Null, double free, use after free | **645 of 645** | compile time, as in Rust |
| Out of bounds, divide by zero, that the harness can make happen | **7,371 of 7,371** | at the bad access |

Not counted: 120 need an input the harness does not give (a random value, a file, a socket), and 194 are not bugs on this target (32-bit-only overflows, floating-point division, buffers that stay terminated). 3,192 cases do not build after porting: they use idioms Safe C has no rule for yet (an array of borrowed pointers, a pointer to a borrowed pointer that the callee frees, a library struct copied as bytes, wide-format printing), or set data only on one path. Every trap counted is one of Safe C's own checks (the harness tells them from the platform's).

A case counts only when Safe C gives a compile error or traps at the bug. [Full table, the port and the exclusions](results.md).
<!-- end generated:summary -->
