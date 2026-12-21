// A forged 'const char **' has an element with no bounds annotation; the
// variable's element is '__null_terminated'. Storing one in the other asserted.
// RUN: %clang_cc1 -triple arm64-apple-macosx -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -O0 -emit-llvm -o - %s | FileCheck %s

// CHECK-LABEL: define {{.*}}@forge_bidi(
// CHECK: %p = alloca %"__bounds_safety::wide_ptr.bidi_indexable"
// CHECK: ret void
__unsafe void forge_bidi(void *_Unchecked a) {
  const char **p = __unsafe_forge_bidi_indexable(const char **, a, 8);
  (void)p;
}
// CHECK-LABEL: define {{.*}}@forge_const_elements(
__unsafe void forge_const_elements(void *_Unchecked a) {
  const char *const *p = __unsafe_forge_bidi_indexable(const char *const *, a, 8);
  (void)p;
}
// CHECK-LABEL: define {{.*}}@forge_single(
__unsafe void forge_single(void *_Unchecked a) {
  const char **p = __unsafe_forge_single(const char **, a);
  (void)p;
}
