// RUN: %clang --target=arm64-apple-macosx -fsafe-c -mllvm -safe-c-ownership=false -Wno-unused-unsafe -O0 -S -emit-llvm %s -o - | FileCheck %s
// Reading an unannotated (non-null) field is checked, except in __unsafe code,
// which may read one to test it for null.
struct box { int *p; };
int use(int *_Nullable p);

// CHECK-LABEL: define {{.*}}@checked(
// CHECK: load ptr, ptr %p
// CHECK-NEXT: icmp ne ptr
int checked(struct box *b) { int *_Nullable q = b->p; return use(q); }

// CHECK-LABEL: define {{.*}}@in_block(
// CHECK: [[V:%.*]] = load ptr, ptr %p
// CHECK-NOT: icmp ne ptr [[V]]
// CHECK: store ptr [[V]]
int in_block(struct box *b) { int *_Nullable q; __unsafe { q = b->p; } return use(q); }

// CHECK-LABEL: define {{.*}}@in_function(
// CHECK: [[V:%.*]] = load ptr, ptr %p
// CHECK-NOT: icmp ne ptr [[V]]
// CHECK: store ptr [[V]]
__unsafe int in_function(struct box *b) { int *_Nullable q = b->p; return use(q); }

// The block ends: the second read is checked.
// CHECK-LABEL: define {{.*}}@after(
// CHECK: [[V:%.*]] = load ptr, ptr %p
// CHECK-NOT: icmp ne ptr [[V]]
// CHECK: store ptr [[V]]
// CHECK: [[W:%.*]] = load ptr, ptr %p
// CHECK-NEXT: icmp ne ptr [[W]]
int after(struct box *b) { int *_Nullable q; __unsafe { q = b->p; } q = b->p; return use(q); }

// Following it is still checked.
// CHECK-LABEL: define {{.*}}@follow(
// CHECK: [[P:%.*]] = load ptr, ptr %p
// CHECK-NEXT: icmp ne ptr [[P]]
__unsafe int follow(struct box *b) { return *b->p; }

void keep(void *_Unchecked p);
int first(int *p);
// '_Unchecked' does not promise an element; a plain pointer does.
// CHECK-LABEL: define {{.*}}@empty_unchecked(
// CHECK-NOT: safec_panic
// CHECK: ret void
__unsafe void empty_unchecked(void) { int a[0]; keep(a); }
// CHECK-LABEL: define {{.*}}@empty_plain(
// CHECK: call void @__safec_panic
__unsafe int empty_plain(void) { int a[0]; return first(a); }
