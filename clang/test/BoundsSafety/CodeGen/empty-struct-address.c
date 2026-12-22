// An empty struct (GNU C) has no bytes, so the address of one may equal its
// upper bound: the check is '<='. CodeGen crashed on the address of an empty
// member, which has no index in the LLVM struct.
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fbounds-safety -emit-llvm %s -o - | FileCheck %s

struct empty {};
struct outer { int x; struct empty e; };
struct flex { char d[0]; };
void f(struct empty *p);
void g(struct flex *p);

// CHECK-LABEL: @local(
// CHECK: icmp ule ptr
// CHECK: call void @f(
void local(void) { struct empty s; f(&s); }

// CHECK-LABEL: @member(
// CHECK: getelementptr inbounds{{.*}} i8, ptr %{{.*}}, i64 4
// CHECK: call void @f(
void member(struct outer *o) { f(&o->e); }

// CHECK-LABEL: @dot(
// CHECK: call void @f(
void dot(void) { struct outer o; f(&o.e); }

// A zero-length array has elements to index, so its struct is not empty.
// CHECK-LABEL: @flexible(
// CHECK: icmp ult ptr
void flexible(void) { struct flex s; g(&s); }
