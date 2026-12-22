// A 'const' global function pointer, or a table of them, never changes.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
void free(void *_Nullable);
typedef long (*fn_t)(const int *);
static long impl(const int *r) { return *r; }
long (*const single)(const int *) = impl;
const fn_t table[] = { impl, impl };
long call(const int *r) { return single(r); }
long call_entry(const int *r, unsigned i) { fn_t f = table[i % 2]; return f(r); }

// One that can be stored to is still shared state.
fn_t writable = impl; // expected-error {{'writable' can be changed by any thread}} expected-error {{'writable' is shared by the whole program and holds a pointer}}
const fn_t *moving = table; // expected-error {{'moving' can be changed by any thread}} expected-error {{'moving' is shared by the whole program and holds a pointer}}

// A call through a 'const' function pointer is a call to its function.
static void end(int *_Owned p) { free(p); }
static void (*const end_fn)(int *_Owned) = end;
void end_twice(int *_Owned p) {
  end_fn(p);
  end_fn(p); // expected-error {{'p' is passed to 'end' after it was passed to 'end' on line 20}}
}
