// 'p += q' with two pointers is invalid C. bounds-safety cast p, still a
// glvalue in a compound assignment, as if it were a value, which hit an
// llvm_unreachable before the error could be reported.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
int *_Nullable g(void);
int h(void) {
  int a[2] = {0};
  int *p = a;
  p += g(); // expected-error-re {{invalid operands to binary expression ('int *__bidi_indexable{{.*}}' and 'int *__single{{.*}}')}}
  return 0;
}
// The file has ordinary errors, so the flow checks skip the bodies that hold them and say so.
// expected-note@* {{1 function body with errors was not checked for nullable pointers, locks or lifetimes}}
// expected-note@* {{above stopped the ownership check}}
