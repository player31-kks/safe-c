// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fclangir -emit-cir %s -o %t.cir
// RUN: FileCheck --check-prefix=CIR %s < %t.cir
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fclangir -emit-llvm %s -o %t-cir.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t-cir.ll
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -emit-llvm %s -o %t.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t.ll

typedef struct { unsigned long v[4]; } S;

void init(volatile S *p) { S s = *p; }
// CIR-LABEL: cir.func {{.*}}@init
// CIR: cir.copy {{.*}} volatile
// LLVM-LABEL: define {{.*}}void @init
// LLVM: call void @llvm.memcpy.p0.p0.i64(ptr {{.*}}, ptr {{.*}}, i64 32, i1 true)

S result(S *p) { return *(volatile S *)p; }
// CIR-LABEL: cir.func {{.*}}@result
// CIR: cir.copy {{.*}} volatile
// LLVM-LABEL: define {{.*}}void @result
// LLVM: call void @llvm.memcpy.p0.p0.i64(ptr {{.*}}, ptr {{.*}}, i64 32, i1 true)

// The read happens even when nothing uses it.
void discard(volatile S *p) { *p; }
// CIR-LABEL: cir.func {{.*}}@discard
// CIR: cir.copy {{.*}} volatile
// LLVM-LABEL: define {{.*}}void @discard
// LLVM: call void @llvm.memcpy.p0.p0.i64(ptr {{.*}}, ptr {{.*}}, i64 32, i1 true)
