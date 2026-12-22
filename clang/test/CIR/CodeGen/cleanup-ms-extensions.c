// -fms-extensions turns on SEH, whose '__try' needs cleanups to unwind. C code
// without '__try' or exceptions needs only the normal cleanup.
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fms-extensions -fclangir -emit-cir %s -o %t.cir
// RUN: FileCheck --check-prefix=CIR %s < %t.cir
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fms-extensions -fclangir -emit-llvm %s -o %t-cir.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t-cir.ll
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -fms-extensions -emit-llvm %s -o %t.ll
// RUN: FileCheck --check-prefix=LLVM %s < %t.ll

void unlock(int *p);
int work(void);

int guarded(void) {
  int lock __attribute__((cleanup(unlock))) = 1;
  return work();
}
// CIR-LABEL: cir.func {{.*}}@guarded
// CIR: cir.call @work
// CIR: cir.call @unlock
// LLVM-LABEL: define {{.*}}i32 @guarded
// LLVM: call i32 @work
// LLVM: call void @unlock
// LLVM: ret i32
