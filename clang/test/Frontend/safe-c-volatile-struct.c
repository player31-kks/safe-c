// A volatile read of a whole struct is checked like a plain one. ClangIR could
// not lower it, so Safe C refused it even in an '__unsafe' function.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %s
void free(void *_Nullable);
typedef struct { unsigned long pte; } pte_t;

pte_t read_volatile(volatile pte_t *p) { return *p; }
__unsafe pte_t read_cast(pte_t *p) { return *(volatile pte_t *)p; }
void discard(volatile pte_t *p) { *p; }

// A volatile copy of a struct that owns memory is still a second owner.
struct owner { int *_Owned _Nullable p; };
void copy(volatile struct owner *o) {
  struct owner a = *o; // expected-error {{this copies bytes that hold owners}}
  free(a.p);
}
