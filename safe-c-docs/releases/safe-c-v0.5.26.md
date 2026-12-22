This release ties errors to the safety rule they enforce, accepts more correct code, and closes several holes in both languages.

**New**

- **Errors are tied to safety rules.** Safe C and Safe C++ now share eleven safety rules, such as Lifetimes, Ownership, Bounds and Data races. 279 errors have a code, such as `SC0004` or `SCX0215`, that belongs to one rule. In C, the bounds errors that come from Apple's `-fbounds-safety` don't have codes. The C++ codes are listed with their rules and fixes in [errors.md](https://github.com/safe-c-project/safe-c/blob/main/safe-c-docs/errors.md). The core rules are also [modeled and proved sound in Lean](https://github.com/safe-c-project/safe-c/blob/main/safe-c-docs/memory-safety.md#proof); the proof covers the rules, not each error or the compiler's code.
- **Views in pairs and nested containers (C++).** `std::pair<int, std::string_view>` and `std::vector<std::vector<std::string_view>>` now work.
- **Bounds proven at compile time (C++).** Mark a hot function `__bounds_proven` and an index that can't be proven in bounds is a compile error. It already worked in C.
- **Inline asm.** Compiler fences and asm that only computes an integer are accepted on 64-bit Arm, as are `cpuid` and `xgetbv` on x86-64. Asm outside a function now needs `__unsafe` in front of it.
- **`arena.h` (C).** Allocate many small blocks and free them all at once. Using a block after the arena is reset or freed is a compile error.

**Safer**

These compiled before and are now errors, so existing code may need a change:

- C: unchecked code next to an `__unsafe` block in the same macro. The block used to turn off checks for the whole macro.
- C++: using a view after its string is gone, when the view was copied out through `->`, a row iterator, or a function that returns a reference to a field
- C++: passing a temporary where the function may keep a borrow of it
- C++: handing out a writable reference to a number that a `shared_ptr` shares
- C++: reading a variable that may not have been set

**Fixed**

- When a non-null pointer turns out to be null, the message names the pointer and says how to fix its declaration.
- Writing a `string_view` to a stream with `out.write(s.data(), s.size())` is accepted, as it was for a `string`.
- `_Atomic _Bool` is accepted in C.
- C: Safe C no longer adds its own null check when you read a pointer field inside `__unsafe`. That check stopped the program before your own `if (!p)` could run.
- C: an empty array can be passed as an `_Unchecked` pointer inside `__unsafe`. It used to stop the program.
- Asm that uses the stack pointer is no longer moved into another function, where the stack pointer is different. The optimization that moved it is now off by default, which also makes optimized code 1% to 12% smaller in the five C ports we measured.
- C: marking a function `__unsafe` when it doesn't need it is a warning, not an error.
- Six compiler crashes in C, including one on the address of an empty struct member.

**Known issue (C)**

If you check with `safecc -fsyntax-only` but build with another compiler, write `= {0}` on every local struct or array that holds pointers, and allocate them with `calloc`, not `malloc`. Safe C zeroes that memory itself, so it doesn't report it when it was never set. Your compiler doesn't zero it, and the program can free a garbage pointer.
