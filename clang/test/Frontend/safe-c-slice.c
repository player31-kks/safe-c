// _Slice: a buffer's elements from an index, checked once where the slice is
// made, so the loop over it has no checks. A slice that does not fit stops
// the program there.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && %t 0
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && not --crash %t 1
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && not --crash %t 2
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && %t 3
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && not --crash %t 4
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && not --crash %t 5
// RUN: %clang -fsafe-c -O2 -DRUN %s -o %t && not --crash %t 6
// RUN: %clang -mllvm -safec-panic-messages=false -fsafe-c -O2 -S -emit-llvm %s -o - | FileCheck %s
// expected-no-diagnostics
#include <stdlib.h>

struct _View window {
  unsigned char *__counted_by(len) out;
  size_t len;
};

// Copies n bytes from back bytes before at to at, as a decompressor does.
// CHECK-LABEL: define {{.*}} @copy_back(
// The loop body has no trap: the checks are where the slices are made.
// CHECK: ubsantrap
// CHECK: for.cond.preheader
// CHECK-NOT: ubsantrap
// CHECK: {{^}}}
void copy_back(struct window *w, size_t at, size_t back, size_t n) {
  _Slice(unsigned char, to, w->out, at, n);
  _Slice(const unsigned char, from, w->out, at - back, n);
  for (size_t i = 0; i < to_n; i++)
    to[i] = from[i];
}

// A row of an image: a slice from a run-time start, read at x - 1 and x + 1.
// Each access is checked on its index against the slice's count, so the
// loop has no check per element and vectorizes.
// CHECK-LABEL: define {{.*}} @row(
// CHECK: ubsantrap
// CHECK: vector.body:
// CHECK-NOT: ubsantrap
// CHECK: {{^}}}
void row(const unsigned char *__counted_by(sn) src, size_t sn,
         unsigned char *__counted_by(dn) dst, size_t dn, size_t y) {
  _Slice(const unsigned char, r, src, y * 64, 64);
  _Slice(unsigned char, d, dst, y * 64, 64);
  for (size_t x = 1; x < 63; x++)
    d[x] = r[x - 1] + r[x + 1];
}

// Indexing a slice outside it still stops the program.
int at(const unsigned char *__counted_by(n) b, size_t n, size_t start,
       long i) {
  _Slice(const unsigned char, s, b, start, 4);
  return s[i];
}
size_t at_u(const unsigned char *__counted_by(n) b, size_t n, size_t i) {
  _Slice(const unsigned char, s, b, 2, 4);
  return s[i - 1];
}

#ifdef RUN
int main(int argc, char **argv) {
  (void)argc;
  unsigned char buf[16] = "abcd";
  struct window w = {buf, sizeof buf};
  int which = argv[1][0] - '0';
  if (which == 0)
    copy_back(&w, 4, 4, 8); // fits: abcdabcdabcd
  if (which == 1)
    copy_back(&w, 4, 5, 2); // starts before the buffer
  if (which == 2)
    copy_back(&w, 12, 4, 8); // runs past its end
  if (which == 3) {
    unsigned char img[64 * 3] = {0}, out[64 * 3] = {0};
    img[64 + 10] = 1;
    row(img, sizeof img, out, sizeof out, 1);
    return out[64 + 9] == 1 && out[64 + 11] == 1 && at(buf, 16, 12, 3) == 0 &&
                   at_u(buf, 16, 1) == 'c'
               ? 0
               : 1;
  }
  if (which == 4)
    return at(buf, 16, 12, 4); // one past the slice, inside the buffer
  if (which == 5)
    return at(buf, 16, 4, -1); // before the slice, inside the buffer
  if (which == 6)
    return (int)at_u(buf, 16, 0); // index 0 - 1 wraps to SIZE_MAX
  return buf[11] == 'd' ? 0 : 1;
}
#endif
