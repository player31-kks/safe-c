// A non-null field that was never set traps when it is read, and the message
// names the field and the declaration to change.
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -mllvm -safe-c-ownership=false -O0 \
// RUN:   -emit-llvm -o - %s | FileCheck %s

struct table { int *_Nullable *rows; };

// CHECK: c"Null check failed: 't->rows' is declared non-null but holds null; if it may be null, declare it with '_Nullable' after its last '*'\00"
// CHECK-NOT: object-size error
int has_rows(struct table *t) { return t->rows != 0; }
