// A function may return an error as a pointer in the last page (the kernel's
// ERR_PTR). The end of what it points to wraps, and passing it on to ask
// whether it is an error must not stop the program.
// RUN: %clang_cc1 -mllvm -safec-panic-messages=false -fsafe-c -fbounds-safety -O2 -triple arm64-apple-macosx -emit-llvm %s -o - | FileCheck %s
// RUN: %clang_cc1 -mllvm -safec-panic-messages=false -fsafe-c -fbounds-safety -O0 -triple arm64-apple-macosx -emit-llvm %s -o - | FileCheck --check-prefix=O0 %s
struct big { unsigned long a[24]; };
struct big *make(long e);
int use(const struct big *_Nullable p);
int use_void(const void *_Nullable p);

// The pointer has not moved, so there is no check left.
// CHECK-LABEL: define {{.*}} @unmoved(
// CHECK-NOT: ubsantrap
// CHECK: ret i32
int unmoved(long e) { struct big *p = make(e); return use(p); }

// CHECK-LABEL: define {{.*}} @unmoved_as_void(
// CHECK-NOT: ubsantrap
// CHECK: ret i32
int unmoved_as_void(long e) { struct big *p = make(e); return use_void(p); }

// One that moved is checked as before.
// CHECK-LABEL: define {{.*}} @moved(
// CHECK: ubsantrap
int moved(struct big *__attribute__((__counted_by__(n))) q, int n, int i) { struct big *p = q + i; return use(p); }

// CHECK-LABEL: define {{.*}} @moved_as_void(
// CHECK: ubsantrap
int moved_as_void(struct big *__attribute__((__counted_by__(n))) q, int n, int i) { struct big *p = q + i; return use_void(p); }

// Reading through it is checked for the wrap, with no way out.
// O0-LABEL: define {{.*}} @read(
// O0-NOT: icmp eq ptr {{.*}}, %wide_ptr.lb
// O0: ubsantrap
// O0: ret i32
int read(long e) { struct big *p = make(e); return (int)p->a[3]; }

// Only a call or a return passes one on. Stored, it stops the program: letting
// it through there costs later checks that the optimizer now removes.
// CHECK-LABEL: define {{.*}} @stored(
// CHECK: ubsantrap
struct holder { struct big *b; };
void stored(struct holder *h, long e) { struct big *p = make(e); h->b = p; }
