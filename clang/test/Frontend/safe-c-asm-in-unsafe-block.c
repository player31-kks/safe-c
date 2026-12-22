// Inline assembly in an '__unsafe' block may use memory. What it is given is
// still checked, and it isn't given memory that holds pointers, which it could
// change without the checks after the block knowing.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify -verify-ignore-unexpected=note %s
// RUN: not %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -include safec.h -DUNMARKED %s 2>&1 | FileCheck --check-prefix=UNMARKED %s
#ifdef UNMARKED
int unmarked(int *p) { int r; __asm__ volatile("ldr %w0, [%1]" : "=r"(r) : "r"(p)); return r; }
// UNMARKED: error: inline assembly can switch off Safe C's checks
#endif
void free(void *_Nullable);
int by_register(int *p) { int r; __unsafe { __asm__ volatile("ldr %w0, [%1]" : "=r"(r) : "r"(p)); } return r; }
int by_memory(int *p) { int r; __unsafe { __asm__ volatile("ldr %w0, %1" : "=r"(r) : "m"(*p)); } return r; }
void store(int *p, int v) { __unsafe { __asm__ volatile("str %w1, %0" : "=m"(*p) : "r"(v)); } }

int after_free(int *_Owned p) {
  int r;
  free(p);
  __unsafe { __asm__ volatile("ldr %w0, [%1]" : "=r"(r) : "r"(p)); } // expected-error {{'p' is used after}}
  return r;
}

struct holder { int *_Owned _Nullable p; };
void changes_owner(struct holder *h) { __unsafe { __asm__ volatile("str xzr, [%0]" : : "r"(h)); } } // expected-error {{memory which holds pointers}}
void changes_field(struct holder *h) { __unsafe { __asm__ volatile("str xzr, %0" : "=m"(h->p)); } } // expected-error {{memory which holds pointers}}
void changes_variable(int *_Owned p) { __unsafe { __asm__ volatile("str xzr, %0" : "=m"(p)); } free(p); } // expected-error {{memory which holds pointers}}
__unsafe void in_function(struct holder *h) { __asm__ volatile("str xzr, [%0]" : : "r"(h)); }
