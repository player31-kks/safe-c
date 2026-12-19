// A subscript whose bounds are its base's own object (a fixed array member, a
// '__counted_by' pointer, '&w[pos]' of one) is checked as 'i >= 0' and
// 'i < n' after SafeCIndexChecksPass, so -O2 folds a check that is provably
// true. Checks that are not provable stay, and an out-of-bounds index traps.
// RUN: %clang -fsafe-c -mllvm -safe-c-ownership=false -O2 -S -emit-llvm %s -o - | FileCheck %s
// RUN: %clang -fsafe-c -mllvm -safe-c-ownership=false -O2 -S -emit-llvm %s -o - -mllvm -safec-index-checks=false | FileCheck %s --check-prefix=OFF
// RUN: %clang -fsafe-c -mllvm -safe-c-ownership=false -DRUN -O2 %s -o %t
// RUN: %t fixed 0 && %t fixed 511
// RUN: not --crash %t fixed 512
// RUN: not --crash %t fixed -1
// RUN: not --crash %t fixed 2305843009213693953
// RUN: not --crash %t fixed -2305843009213693951
// RUN: %t counted 0 && %t counted 9
// RUN: not --crash %t counted 10
// RUN: not --crash %t counted -1
// RUN: not --crash %t counted 2305843009213693953
// RUN: %t offset 0 && %t offset 8 && %t offset -1
// RUN: not --crash %t offset 9
// RUN: not --crash %t offset -2
// RUN: %t shrink 3
// RUN: not --crash %t shrink 4
// RUN: %t window 6 && %t window 0
// RUN: not --crash %t window 7
// RUN: not --crash %t window -1

#include <stddef.h>
#include <stdint.h>

typedef struct { uint16_t next; uint8_t nb; uint8_t add; uint32_t base; } sym;
typedef struct { sym hdr; sym cells[512]; } tab;

// Provably in range: no ordered compare is left, only the null test of 't'.
// CHECK-LABEL: define {{.*}} @fixed_masked(
// CHECK-NOT: icmp {{u|s}}
// CHECK: ret i32
// OFF-LABEL: define {{.*}} @fixed_masked(
// OFF: icmp ugt ptr
uint32_t fixed_masked(const tab *t, size_t s) { return t->cells[s & 511].base; }

// CHECK-LABEL: define {{.*}} @counted_masked(
// CHECK-NOT: icmp {{u|s}}
// CHECK: ret i32
uint32_t counted_masked(const sym *__counted_by(513) t, size_t s) {
  return t[s & 511].base;
}

// An explicit check against the count leaves nothing more to check.
// CHECK-LABEL: define {{.*}} @counted_checked(
// CHECK: icmp ult i64 %s, %n
// CHECK-NOT: icmp {{[us][lg][te]}} ptr
// CHECK-NOT: safec.idx
// CHECK: ret i32
uint32_t counted_checked(const sym *__counted_by(n) t, size_t n, size_t s) {
  if (s >= n)
    __builtin_trap();
  return t[s].base;
}

// '&w[pos]' to a counted pointer after 'pos <= size': the range test folds.
// CHECK-LABEL: define {{.*}} @window_pos(
// CHECK: icmp ugt i64 %pos, %size
// CHECK: icmp ugt i64 %add, %sub
// CHECK-NOT: icmp {{[us][lg][te]}} ptr
// CHECK-NOT: safec.idx
// CHECK: call void @k(
// OFF-LABEL: define {{.*}} @window_pos(
// OFF: icmp ugt ptr
__attribute__((noinline)) void k(unsigned char *__counted_by(n) d, size_t n);
void slow(void);
void window_pos(unsigned char *__counted_by(size) w, size_t size, size_t pos,
                size_t n) {
  if (pos > size || n + 32 > size - pos) {
    slow();
    return;
  }
  k(&w[pos], n + 32);
}

// Not provable: the checks stay, as index compares.
// CHECK-LABEL: define {{.*}} @fixed_any(
// CHECK-DAG: icmp sgt i64 %s, 511
// CHECK-DAG: icmp slt i64 %s, 0
uint32_t fixed_any(const tab *t, size_t s) { return t->cells[s].base; }

// A signed index keeps its lower check too.
// CHECK-LABEL: define {{.*}} @counted_signed(
// CHECK-DAG: icmp slt i64 %s, %n
// CHECK-DAG: icmp {{slt i64 %s, 0|sgt i64 %s, -1}}
uint32_t counted_signed(const sym *__counted_by(n) t, long n, long s) {
  return t[s].base;
}

// The base is 't + 1': the last valid index is n - 2.
// CHECK-LABEL: define {{.*}} @offset_base(
// CHECK-DAG: %[[C:.*]] = add nsw i64 %n, -1
// CHECK-DAG: icmp slt i64 %s, %[[C]]
// CHECK-DAG: icmp slt i64 %s, -1
uint32_t offset_base(const sym *__counted_by(n) t, size_t n, size_t s) {
  const sym *u = t + 1;
  return u[s].base;
}

#ifdef RUN
#include <stdlib.h>
#include <string.h>

static tab T;
static sym C[10];

// The count shrinks between the explicit check and the access: the access is
// checked against the new count.
static __attribute__((noinline)) uint32_t shrink(sym *__counted_by(n) p,
                                                 size_t n, size_t i, size_t m) {
  if (i >= n)
    return 0;
  p = p;
  n = m;
  return p[i].base;
}

static unsigned char Win[16];
static __attribute__((noinline)) void k2(unsigned char *__counted_by(n) d,
                                         size_t n) {
  d[n - 1] = 1;
}
static __attribute__((noinline)) void window(unsigned char *__counted_by(size) w,
                                             size_t size, long pos) {
  k2(&w[pos], 10);
}

void slow(void) {}
void k(unsigned char *__counted_by(n) d, size_t n) {}

int main(int argc, char **argv) {
  if (argc < 3)
    return 2;
  long i = strtol(argv[2], NULL, 10);
  if (!strcmp(argv[1], "fixed"))
    return (int)fixed_any(&T, (size_t)i);
  if (!strcmp(argv[1], "counted"))
    return (int)counted_signed(C, 10, i);
  if (!strcmp(argv[1], "offset"))
    return (int)offset_base(C, 10, (size_t)i);
  if (!strcmp(argv[1], "shrink"))
    return (int)shrink(C, 10, (size_t)i, 4);
  if (!strcmp(argv[1], "window")) {
    window(Win, 16, i);
    return 0;
  }
  return 2;
}
#endif
