// '__unsafe' and ownership. On a function it turns ownership checking off (and
// a function whose body would pass gets a warning); a block keeps it on, but may
// follow an '_Unchecked' pointer. '_Trusted', which these replaced, is gone.
// Ownership runs only on a file Sema accepted, so each case is its own file.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -triple arm64-apple-macosx13 -include safec.h \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %t/fn.c
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -triple arm64-apple-macosx13 -include safec.h \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %t/block.c
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -triple arm64-apple-macosx13 -include safec.h \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %t/trusted.c

//--- fn.c
void free(void *_Nullable);
struct tree { int v; struct tree *_Unchecked _Nullable up; };

// Unchecked inside: a double free compiles. Nothing Sema rejects is in it, and
// it is not reported as an unused '__unsafe' either.
__unsafe void twice(int *_Owned p) {
  free(p);
  free(p);
}

// The body passes the ownership checks, so the '__unsafe' would only hide
// later mistakes.
__unsafe int clean(int a) { return a + 1; } // expected-warning {{'clean' is '__unsafe', which turns off its ownership checks, but its body passes them; keep them on: remove '__unsafe' from the function and put only the lines that need it in an '__unsafe { }' block}}

// Following an '_Unchecked' pointer is all this one does: a block does that.
__unsafe int up_value(const struct tree *t) { // expected-warning {{'up_value' is '__unsafe', which turns off its ownership checks, but its body passes them}}
  const struct tree *_Unchecked _Nullable u = t->up;
  return u ? u->v : 0;
}

// What only an '__unsafe' function's signature can promise: '...' is neither
// freed nor kept.
__unsafe int count(int n, ...) { return n; }
int call_count(int *p) { return count(1, p); }

// An '__unsafe' that allows 'no_thread_safety_analysis' keeps the ownership
// checks, and is not asked to shrink to a block.
__unsafe __attribute__((no_thread_safety_analysis)) void lock_like(int *p) { (void)p; }
__unsafe __attribute__((no_thread_safety_analysis)) void lock_twice(int *_Owned p) {
  free(p); // expected-note {{'p' is freed here}}
  free(p); // expected-error {{'p' is freed after it was freed}}
}

// The warning can be turned off like any other.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-unsafe"
__unsafe int quiet(int a) { return a + 1; }
#pragma clang diagnostic pop

//--- block.c
void free(void *_Nullable);
struct tree { int v; struct tree *_Unchecked _Nullable up; };

int up_value(const struct tree *t) {
  const struct tree *_Unchecked _Nullable u = t->up;
  int v = 0;
  __unsafe {
    if (u)
      v = u->v;
  }
  return v;
}

int up_value_outside(const struct tree *t) {
  const struct tree *_Unchecked _Nullable u = t->up;
  return u ? u->v : 0; // expected-error {{an '_Unchecked' pointer is followed only inside '__unsafe'}}
}

// A block lifts Sema's rules, not ownership.
void twice(int *_Owned p) {
  __unsafe {
    free(p); // expected-note {{'p' is freed here}}
    free(p); // expected-error {{'p' is freed after it was freed}}
  }
}

//--- trusted.c
// '_Trusted' was merged into a function's '__unsafe'; it is no longer defined.
_Trusted void old(int *p) { (void)p; } // expected-error {{unknown type name '_Trusted'}}
// The file has ordinary errors, so the flow checks skip the bodies that hold them and say so.
// expected-note@* {{1 function body with errors was not checked for nullable pointers, locks or lifetimes}}
// expected-note@* {{above stopped the ownership check}}
