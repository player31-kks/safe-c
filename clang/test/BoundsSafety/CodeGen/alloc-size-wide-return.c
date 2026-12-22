// A __bidi_indexable result is returned through a hidden first argument, so
// 'allocsize(0)' would name that argument, which the IR verifier refuses.
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fbounds-safety -emit-llvm %s -o - | FileCheck %s
// RUN: %clang_cc1 -triple arm64-apple-macosx13 -fbounds-safety -emit-llvm %s -o - | FileCheck %s
#include <ptrcheck.h>
typedef __SIZE_TYPE__ size_t;
__attribute__((alloc_size(1))) void *__bidi_indexable wide(size_t n);
__attribute__((alloc_size(1))) void *__single thin(size_t n);
void *__bidi_indexable a(size_t n) { return wide(n); }
void *__single b(size_t n) { return thin(n); }
// CHECK: declare void @wide(ptr {{.*}}sret{{.*}}, i64 noundef) #[[WIDE:[0-9]+]]
// CHECK: declare ptr @thin(i64 noundef) #[[THIN:[0-9]+]]
// CHECK-NOT: attributes #[[WIDE]] = {{.*}}allocsize
// CHECK: attributes #[[THIN]] = {{.*}}allocsize(0)
