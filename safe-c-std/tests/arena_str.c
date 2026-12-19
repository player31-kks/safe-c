// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/arena_str.c -o /tmp/arena_str
/* arena_str: copies kept by nodes across many chunks read back intact. */
#include <stdio.h>
#include "../arena.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct sym { struct arena_str *_Nullable _In_pool s; struct sym *_Nullable _In_pool next; };
static struct sym *_Nullable _In_pool_of(a) push(struct arena *a, const char *__counted_by(n) t, size_t n,
                                                 struct sym *_Nullable _In_pool_of(a) next) {
  struct sym *_Nullable y = ARENA_ALLOC(a, struct sym);
  if (!y)
    return NULL;
  y->s = arena_str(a, t, n);
  y->next = next;
  return y;
}
static long sum(const struct arena_str *s) {
  long t = 0;
  for (uint32_t i = 0; i < s->len; i++)
    t += s->b[i];
  return t;
}
static long total(const struct sym *_Nullable c, long *count) {
  long t = 0;
  while (c) {
    if (c->s)
      t += sum(c->s) * 1000 + c->s->len;
    (*count)++;
    c = c->next;
  }
  return t;
}
int main(void) {
  struct arena *_Owned _Nullable a = arena_new(64);
  CHECK(a != NULL);
  if (!a)
    return 1;
  char buf[8] = "abcdefg";
  struct sym *_Nullable l = NULL;
  long want = 0;
  for (int i = 0; i < 1000; i++) {
    size_t n = (size_t)(i % 8);
    l = push(a, buf, n, l);
    CHECK(l != NULL);
    for (size_t j = 0; j < n; j++)
      want += buf[j] * 1000;
    want += (long)n;
  }
  long count = 0;
  CHECK(total(l, &count) == want && count == 1000);
  struct arena_str *_Nullable e = arena_str(a, buf, 0);
  CHECK(e != NULL && e->len == 0);
  arena_free(a);
  return 0;
}
