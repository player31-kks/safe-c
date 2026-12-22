// The count checked for 'p' is the one 'n' is given, not the next field's.
// RUN: %clang_cc1 -triple arm64-apple-macosx13 -fbounds-safety -O2 -emit-llvm %s -o - | FileCheck %s
#include <ptrcheck.h>
struct s { unsigned : 8; int n; int *__counted_by(n) p; int pad; };
void use(struct s *);
// CHECK-LABEL: @f(
// CHECK: icmp ult i32 %n, 3
// CHECK: trap
void f(int n) {
  int a[2] = {1, 2};
  struct s x = { .n = n, .p = a, .pad = 1 };
  use(&x);
}
