// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fclangir -emit-cir %s -o %t.cir
// RUN: FileCheck --check-prefix=CIR %s < %t.cir
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fclangir -emit-llvm -O1 %s -o %t-cir.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t-cir.ll
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -emit-llvm -O1 %s -o %t.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t.ll

struct in { int x; int y[4]; };
struct s { int head; struct in a[8]; };

unsigned long one(int i) { return __builtin_offsetof(struct s, a[i]); }
// CIR-LABEL: cir.func {{.*}}@one
// CIR: %[[I:.*]] = cir.cast integral %{{.*}} : !s32i -> !u64i
// CIR: %[[SIZE:.*]] = cir.const #cir.int<20> : !u64i
// CIR: cir.mul %[[I]], %[[SIZE]] : !u64i
// LLVM-LABEL: define {{.*}}i64 @one(
// LLVM: sext i32 %{{.*}} to i64
// LLVM: mul nsw i64 %{{.*}}, 20
// LLVM: add nsw i64 %{{.*}}, 4

// Two indexes, a field between them, and an unsigned index.
unsigned long two(unsigned i, long j) { return __builtin_offsetof(struct s, a[i].y[j]); }
// LLVM-LABEL: define {{.*}}i64 @two(
// LLVM: zext i32 %{{.*}} to i64
// LLVM: ret i64

unsigned long flag(_Bool b) { return __builtin_offsetof(struct s, a[b]); }
// LLVM-LABEL: define {{.*}}i64 @flag(
// LLVM: ret i64
