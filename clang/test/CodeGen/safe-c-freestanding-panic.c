// A freestanding program has no fflush or dprintf, so __safec_panic_at only
// traps there. It is weak: a kernel can define its own to report the message.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -g -S -emit-llvm %t/uses.c -o - | FileCheck %s
// RUN: %clang -target x86_64-linux-gnu -fsafe-c -ffreestanding -nostdinc -g -S -emit-llvm %t/defines.c -o - | FileCheck --check-prefix=OWN %s

//--- uses.c
int get(const int *__counted_by(n) p, int n, int i) { return p[i]; }
// CHECK-NOT: fflush
// CHECK-NOT: dprintf
// CHECK: define weak hidden void @__safec_panic_at(ptr
// CHECK-NEXT: call void @llvm.trap()
// CHECK-NEXT: unreachable
// CHECK-NOT: fflush
// CHECK-NOT: dprintf

//--- defines.c
int get(const int *__counted_by(n) p, int n, int i) { return p[i]; }
__unsafe __attribute__((noreturn)) void __safec_panic_at(const void *_Unchecked record) { (void)record; for (;;) { } }
// OWN: define {{.*}}void @__safec_panic_at(ptr
// OWN-NOT: llvm.trap
// OWN: br label
