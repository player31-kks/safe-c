// Macros the safe-cxx-std headers share. The headers are plain C++17: under
// -fsafe-cxx (safec++) they are system headers whose code is trusted, and
// these macros carry what the checker needs; any other compiler sees nothing.
#pragma once

#if __cplusplus < 201703L
#error "safe-cxx-std needs C++17 or later"
#endif

// The keywords -fsafe-cxx defines. Any other compiler needs this header to
// build a file that uses them: there they expand to nothing, and
// `__unsafe { ... }` is an ordinary block. safec.h does the same for C.
#ifndef __SAFE_CXX__
#ifndef __unsafe
#define __unsafe
#endif
#ifndef __bounds_proven
#define __bounds_proven
#endif
#ifndef __bounds_unproven
#define __bounds_unproven
#endif
#endif

// SAFE_CXX_VOUCHED marks a function or class whose body is trusted and that
// checked code may call: the reviewer of this header vouches for it, as for
// an __unsafe function in a checked file. It must be on the first declaration.
#ifdef __SAFE_CXX__
#define SAFE_CXX_VOUCHED __unsafe
#else
#define SAFE_CXX_VOUCHED
#endif

// What a result borrows, and which classes own what they hold. Clang reads
// these without -fsafe-cxx too; other compilers would warn about the
// unknown attribute namespace, so they see nothing.
#ifdef __clang__
#define SAFE_CXX_LIFETIMEBOUND [[clang::lifetimebound]]
#define SAFE_CXX_OWNER [[gsl::Owner]]
#else
#define SAFE_CXX_LIFETIMEBOUND
#define SAFE_CXX_OWNER
#endif

// Named lifetime contracts (safe-cxx.md): which borrow a result or a field
// carries. Only Safe C++'s clang has them.
#if defined(__has_cpp_attribute) && __has_cpp_attribute(clang::lifetime_params)
#define SAFE_CXX_LIFETIME_PARAMS(...) [[clang::lifetime_params(__VA_ARGS__)]]
#define SAFE_CXX_LIFETIME(p) [[clang::lifetime(p)]]
#define SAFE_CXX_LIFETIMES(...) [[clang::lifetimes(__VA_ARGS__)]]
#else
#define SAFE_CXX_LIFETIME_PARAMS(...)
#define SAFE_CXX_LIFETIME(p)
#define SAFE_CXX_LIFETIMES(...)
#endif

// Every annotation -fsafe-cxx reads, one per @annotation line:
//   @annotation SPELLING | FROM | API NOTES KEY | WRITTEN IN | MEANING | RUST | EXAMPLE
// clang/utils/safe-c/gen-readme.ts makes the C++ table in
// safe-c-docs/annotations.md from these lines, and
// clang/test/SemaCXX/safe-cxx-annotation-examples.cpp from their examples
// (a "library header" example is compiled in a system header, the others in
// checked code). Library marks are claims the checker cannot check, so in
// checked code they are refused; they are reviewed like an __unsafe body.
/*
   @annotation `[[gsl::Owner]]` | Clang | `SafeCXXKind: owner` | library header | a container: owns what it holds; a reference or iterator into it borrows it, and a non-const method ends those borrows. A promise that it checks its bounds | `Vec<T>` | `template <class T> struct [[gsl::Owner]] small_vec { T &operator[](int i); int size() const; };`
   @annotation `[[gsl::Pointer]]` | Clang | `SafeCXXKind: view` | library header | a view: borrows what it was made from, and may not outlive it | `&'a T`, or a struct with a lifetime | `struct [[gsl::Pointer]] text_ref { const char *data() const; int size() const; };`
   @annotation `[[clang::safe_cxx_effect(e)]]` | Safe C++ | `SafeCXXEffect:` | library header | on an owner's method: `reads` (a borrow of the object survives the call), `keeps_elements` (a reference to an element survives, an iterator does not) or `invalidates`; a non-const method without it invalidates | `&self` versus `&mut self` | `template <class T> struct [[gsl::Owner]] stack { [[clang::safe_cxx_effect(reads)]] const T &top() const; [[clang::safe_cxx_effect(invalidates)]] void push(T v); };`
   @annotation `[[clang::trusted_interface]]` | Safe C++ | `TrustedInterface: true` | library header | on a class that is neither a container nor a view (an event, an executor): checked code may call its methods, and its fields hold no borrows. On a function: checked code may call it though its parameters do not make it callable | a safe API over `unsafe` code | `class [[clang::trusted_interface]] event { public: void set(); bool is_set() const; }; [[clang::trusted_interface]] int event_count();`
   @annotation `capability("name")` | Clang (Thread Safety Analysis) | none | library header | on a library's lock class: the same as `[[clang::trusted_interface]]`, so a lock doesn't need a Safe C++ mark | `Mutex<T>` | `class __attribute__((capability("mutex"))) spin_lock { public: void lock(); void unlock(); };`
   @annotation `[[clang::unsafe_buffer_usage]]` | Clang (Safe Buffers) | `UnsafeBufferUsage: true` | library header or checked code | checked code may not call it; the library's own templates still do | `unsafe fn` | `struct ring { [[clang::unsafe_buffer_usage]] void *raw(); };`
   @annotation `[[clang::thread_access(a)]]` | Safe C++ | `ThreadAccess:` | library header | what threads may do with an object of the class, where the fields do not say: `one_thread` (it stays on one thread), `shared_owner` (it shares its object: movable when that object is shareable), `movable` (it may move to another thread when its type arguments may), `shareable` (several threads may also use it at once) | `!Send`, `Arc<T>`, `Send`, `Sync` | `struct [[clang::thread_access(shareable)]] hit_counter { int hits_; };`
   @annotation `[[clang::lifetimebound]]` | Clang | `Lifetimebound: true` (on a parameter) | checked code or library header | on a parameter: the result borrows it; after a method's parameter list: the result borrows the object | `fn f<'a>(a: &'a T) -> &'a U` | `const int &larger(const int &a [[clang::lifetimebound]], const int &b [[clang::lifetimebound]]) { return a > b ? a : b; }`
   @annotation `[[clang::lifetime_capture_by(x)]]`, `[[clang::lifetime_capture_by_this]]` | Clang | none | checked code or library header | on a parameter: the function keeps it in `x` (another parameter) or in the object, which then borrows it | pushing a `&'a T` into a `&mut Vec<&'a T>` | `struct ref_list; void keep_in(ref_list &out, const int &v [[clang::lifetime_capture_by(out)]]); struct int_refs { void add(const int &v [[clang::lifetime_capture_by_this]]); };`
   @annotation `[[clang::lifetime_params(a)]]`, `[[clang::lifetime(a)]]` | Safe C++ | none | checked code or library header | a class with named lifetime parameters, and the field that carries each; each is tracked on its own | `struct S<'a> { r: &'a T }` | `struct [[clang::lifetime_params(a)]] cursor { [[clang::lifetime(a)]] const int &at; };`
   @annotation `[[clang::lifetimes(b = p)]]` | Safe C++ | none | checked code or library header | which parameter (or `this`, or a lifetime of the method's class) each borrow of the result (`return`, or a lifetime parameter of the result's class) comes from | the lifetimes in a Rust signature | `[[clang::lifetimes(return = a)]] const int &first_of(const int &a, const int &b) { return a; }`
   @annotation `__unsafe` | Safe C++ | none | checked code or library header | a function or class whose body is not checked and that checked code may call: its author vouches for it, and its callers are held to its signature | an `unsafe` block inside a safe function | `__unsafe int low_byte(int x) { return x & 0xff; }`
   @annotation `SAFE_CXX_VOUCHED`, `SAFE_CXX_OWNER`, `SAFE_CXX_LIFETIMEBOUND`, `SAFE_CXX_LIFETIME_PARAMS`, `SAFE_CXX_LIFETIME`, `SAFE_CXX_LIFETIMES` | safe-cxx-std | none | library header | `__unsafe`, `[[gsl::Owner]]`, `[[clang::lifetimebound]]` and the lifetime attributes, spelled so that other compilers see nothing (this file) | | `#include <safe/config.hpp>`
*/
