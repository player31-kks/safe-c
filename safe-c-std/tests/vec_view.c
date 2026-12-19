// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/vec_view.c -o /tmp/vec_view
/* Resize and views: a view sees len elements, writes through it land in v. */
#include <stdio.h>
#define VEC_NAME ints
#define VEC_TYPE int
#include "../vec.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static long sum(struct ints *v) {
  if (!v->p)
    return 0;
  VEC_VIEW(a, *v);
  long s = 0;
  for (size_t i = 0; i < a_n; i++)
    s += a[i];
  return s;
}
int main(void) {
  struct ints v = {0};
  CHECK(sum(&v) == 0);
  CHECK(ints_resize(&v, 100) && v.len == 100 && v.cap >= 100);
  CHECK(v.p != NULL);
  if (!v.p)
    return 1;
  {
    VEC_VIEW(a, v);
    CHECK(a_n == 100);
    for (size_t i = 0; i < a_n; i++)
      a[i] = (int)i;
  }
  CHECK(sum(&v) == 4950);
  CHECK(ints_resize(&v, 10) && v.len == 10 && sum(&v) == 45);
  CHECK(ints_resize(&v, 20) && v.len == 20 && sum(&v) == 45); /* 10..19 zero again */
  CHECK(ints_add(&v, 5) && sum(&v) == 50);
  ints_free(&v);
  return 0;
}
