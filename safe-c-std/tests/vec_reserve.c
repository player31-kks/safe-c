// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/vec_reserve.c -o /tmp/vec_reserve
/* Reserve, then add: one allocation, which cap shows (a grow would leave it at 2 * len + 8). */
#include <stdio.h>
#include <string.h>
#define VEC_NAME ints
#define VEC_TYPE int
#include "../vec.h"
#define VEC_NAME names
#define VEC_TYPE char *_Owned _Nullable __null_terminated
#define VEC_BORROW char *_Nullable __null_terminated
#define VEC_OWNED 1
#include "../vec.h"
/* (exit, not return: a failed check ends the test, with whatever it holds) */
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
enum { N = 100000 };
int main(void) {
  struct ints v = {0};
  CHECK(ints_reserve(&v, 0) && v.p == NULL);
  CHECK(ints_reserve(&v, N) && v.cap == N && v.len == 0);
  for (int i = 0; i < N; i++)
    CHECK(ints_add(&v, i));
  CHECK(v.cap == N && v.len == N);
  CHECK(ints_reserve(&v, 10) && v.cap == N); /* smaller: nothing changes */
  CHECK(ints_reserve(&v, N + 5) && v.cap == N + 5 && v.len == N);
  int x = 0;
  CHECK(ints_get(&v, N - 1, &x) && x == N - 1 && ints_get(&v, 0, &x) && x == 0);
  CHECK(!ints_reserve(&v, SIZE_MAX / 2) && v.cap == N + 5); /* too big: v is kept */
  ints_free(&v);
  CHECK(ints_reserve(&v, 3) && v.cap == 3 && ints_add(&v, 7) && ints_get(&v, 0, &x) && x == 7);
  ints_free(&v);

  struct names n = {0};
  CHECK(names_add(&n, strdup("a")));
  CHECK(names_reserve(&n, 50) && n.cap == 50 && n.len == 1);
  for (int i = 0; i < 49; i++)
    CHECK(names_add(&n, strdup("b")));
  CHECK(n.cap == 50 && n.len == 50);
  char *_Nullable __null_terminated s = names_at(&n, 0);
  CHECK(s != NULL && s[0] == 'a');
  names_free(&n);
  puts("ok");
  return 0;
}
