// The address of a 'const' global whose struct this file never sees, used as a
// marker.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %s
struct opq;
extern const struct opq sentinel;
static inline int is_sentinel(const struct opq *p) { return p == &sentinel; }
int f(const struct opq *p) { return is_sentinel(p); }

// One that can be changed is refused as before.
extern struct opq changing; // expected-error {{'changing' can be changed by any thread}}
int g(struct opq *p) { return p == &changing; } // expected-error {{this global holds pointers}}

// A struct this file does see is judged by its fields.
struct holder { int *_Owned _Nullable p; };
extern const struct holder held; // expected-error {{'held' is shared by the whole program and holds a pointer}}
int h(const struct holder *p) { return p == &held; } // expected-error {{this global holds pointers}}
