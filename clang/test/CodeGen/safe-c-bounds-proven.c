// A function marked __bounds_proven has no run-time bounds check for an access
// the compiler proved; the same code unmarked keeps its check. An obligation
// Sema did not record stops code generation instead of being dropped
// (-safe-c-bounds-drop-proofs forces one).
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -emit-llvm -o - %s | FileCheck %s
// RUN: not %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -mllvm -safe-c-bounds-drop-proofs=true \
// RUN:   -emit-llvm -o /dev/null %s 2>&1 | FileCheck %s --check-prefix=BACKSTOP

typedef __SIZE_TYPE__ size_t;

// CHECK-LABEL: define{{.*}} i32 @sum(
// CHECK-NOT: trap
// BACKSTOP: error: unproven bounds check reached code generation; this is a compiler bug, please report it
__bounds_proven int sum(const int *__counted_by(n) p, size_t n) {
  int s = 0;
  for (size_t k = 0; k < n; ++k)
    s += p[k];
  return s;
}

// CHECK-LABEL: define{{.*}} i32 @sum_unmarked(
// CHECK: trap
int sum_unmarked(const int *__counted_by(n) p, size_t n) {
  int s = 0;
  for (size_t k = 0; k < n; ++k)
    s += p[k];
  return s;
}

// CHECK-LABEL: define{{.*}} i32 @local(
// CHECK-NOT: trap
__bounds_proven int local(int i) {
  int a[10] = {0};
  if (i < 0 || i >= 10)
    return -1;
  return a[i];
}

// CHECK-LABEL: define{{.*}} i32 @local_unmarked(
// CHECK: trap
int local_unmarked(int i) {
  int a[10] = {0};
  if (i < 0 || i >= 10)
    return -1;
  return a[i];
}
