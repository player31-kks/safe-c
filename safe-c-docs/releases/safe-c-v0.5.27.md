This release fixes the compiler problems found by an independent [port of the Linux kernel](https://github.com/ramosian-glider/safe-c-linux), and checks that memory from a library's own allocator is freed by the right function.

**New**

- **Memory from a library's allocator (C).** A block may only be freed by the function that belongs to its allocator. Plain `_Owned` means `free`. For anything else, say which function:

  ```c
  struct session { unsigned char *_Owned_by(sodium_free) _Nullable key; };
  free(_Take(s->key));   // error: this is declared as freed by 'sodium_free', not 'free'
  ```

  The rule is [proved in Lean](https://github.com/safe-c-project/safe-c/blob/main/safe-c-lean/SafeC/Family.lean).
- **Kernels and firmware (C).** These can't use the C library, so there's no `printf` or `abort` to report a failed check with. Build with `-ffreestanding`, and a failed check stops on a trap instruction, or calls your own `__safec_panic_at` if you define one.
- **Linking with code Safe C didn't build (C).** Put `__unsafe` on a declaration to vouch for one symbol, or build a file with `-fno-safe-c-link-check` to vouch for every symbol it uses.
- **CRC and vector instructions (C).** An `__unsafe` function can use the `target` attribute and headers such as `arm_acle.h`.
- **C++ files build with any compiler.** Include `<safe/config.hpp>`, and GCC, MSVC and stock Clang accept `__unsafe` and `__bounds_proven`.

**Safer**

These compiled before and are now errors in C, so existing code may need a change:

- Casting a pointer to a type that can't share memory with it, such as a byte buffer to a struct. The optimizer assumes the two never overlap, so a read could return an old value. Use `memcpy(&h, buf, sizeof h)`, whose size is checked.
- `NULL` in an array of non-null pointers, or written into a non-null field. It used to stop the program when it was read. Declare it `_Nullable`: `const char *_Nullable const names[] = {"a", NULL};`
- Giving `malloc` memory to a library's free function, or a library's memory to `free` or `realloc`.
- Keeping a `popen` file in a plain `FILE *_Owned`. Use `FILE *_Owned_by(pclose)`.
- Using a pointer after a null check that a later part of the same condition undid.
- Going past the end of an array whose size was read from the wrong field, in a struct with an unnamed bit-field.

**Fixed (C)**

- Null checks inside `unlikely()`, `WARN_ON()` and the condition of `?:` count.
- `const` function pointers, tables of them, and `const` tables of pointers to `const` structs can be globals.
- `__unsafe` works in more places: globals that hold pointers, register variables, static locals, assembly that uses memory, and functions that ClangIR can't lower.
- A program can define its own `abort` and pass it as a callback, and any function that never returns can be passed as one.
- `extern typeof(f) f;`, volatile reads of a whole struct, and `cleanup` with `-fms-extensions` compile.
- The link check no longer fails for files that agree.
- `alloc_size` on a function that returns a `__bidi_indexable` pointer no longer crashes the compiler.

**Known issues (C)**

- A table that ends in `{0}` still compiles, and stops the program if a loop tests a non-null field to find the end. Declare that field `_Nullable`.
- If you check with `safecc -fsyntax-only` but build with another compiler, write `= {0}` on every local struct or array that holds pointers, and allocate them with `calloc`, not `malloc`. Safe C zeroes that memory itself, so it doesn't report it when it was never set. Your compiler doesn't zero it, and the program can free a garbage pointer.
