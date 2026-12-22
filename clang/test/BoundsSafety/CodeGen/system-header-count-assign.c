// Assignments to '__counted_by' and '__ended_by' groups in a system or legacy
// header get no bounds check. CodeGen and ClangIR crashed on their operands.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fbounds-safety -isystem %t -emit-llvm %t/main.c -o - | FileCheck %s
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fsafe-c -fbounds-safety -mllvm -safe-c-ownership=true -I %t -fsyntax-only -verify %t/main.c

//--- buf.h
#pragma clang safe_c legacy
struct buf { char *__attribute__((counted_by(size))) data; int size; };
struct range { char *__attribute__((ended_by(end))) start; char *end; };
int next(void);

// CHECK-LABEL: @count(
// CHECK: store i32 {{%.*}}, ptr %size
void count(struct buf *b, int n) { b->size = n; }

// CHECK-LABEL: @compound(
// CHECK: call i32 @next()
// CHECK-NOT: call i32 @next()
// CHECK: store i32 {{%.*}}, ptr %size
void compound(struct buf *b) { b->size += next(); }

// CHECK-LABEL: @both(
// CHECK: store ptr {{%.*}}, ptr %data
// CHECK: store i32 {{%.*}}, ptr %size
void both(struct buf *b, char *p, int n) { b->data = p; b->size = n; }

// CHECK-LABEL: @range(
// CHECK: store ptr {{%.*}}, ptr %end
void range(struct range *r, char *p) { r->end = p; }

int after(void); // The last function in a header is checked.

//--- main.c
// expected-no-diagnostics
#include <buf.h>
