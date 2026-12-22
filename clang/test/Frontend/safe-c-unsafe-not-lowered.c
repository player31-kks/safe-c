// The ownership check runs on ClangIR. Code ClangIR cannot lower is an error in
// a checked function, and the error says to move it into an '__unsafe' one, so
// there it is accepted: that body was never going to be checked.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %t/checked.c
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %t/unsafe.c

//--- checked.c
int bump(void) {
  _Atomic int a = 0;
  a += 3; // expected-error {{Safe C cannot check this yet}}
  return a;
}

// '__unsafe' on a block leaves the function checked.
int bump_block(void) {
  _Atomic int a = 0;
  __unsafe { a += 3; } // expected-error {{Safe C cannot check this yet}}
  return a;
}

//--- unsafe.c
void free(void *_Nullable);

__unsafe int bump_unsafe(void) {
  _Atomic int a = 0;
  a += 3;
  return a;
}

// Its callers are checked as before.
void twice(int *_Owned p) {
  bump_unsafe();
  free(p);
  free(p); // expected-error {{'p' is freed after it was freed}}
}
