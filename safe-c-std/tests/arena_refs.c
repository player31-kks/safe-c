// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/arena_refs.c -o /tmp/arena_refs
/* ARENA_REFS: pointers kept across growth read back; a reset ends them all. */
#include <stdio.h>
#include "../arena.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct item { int32_t key, val; };
ARENA_REFS(marks, struct item);
static long total(const struct marks *m) {
  long t = 0;
  for (size_t i = 0; i < m->len && i < m->cap; i++) {
    const struct item *_Nullable q = m->v[i].p;
    if (q)
      t += q->val;
  }
  return t;
}
int main(void) {
  struct arena *_Owned _Nullable a = arena_new(64);
  if (!a)
    return 1;
  for (int round = 0; round < 2; round++) {
    struct marks *_Nullable m = NULL;
    for (int i = 0; i < 1000; i++) {
      struct item *_Nullable it = ARENA_ALLOC(a, struct item);
      CHECK(it != NULL);
      if (!it)
        exit(1);
      it->val = i;
      m = marks_add(a, m, it);
      CHECK(m != NULL);
      if (!m)
        exit(1);
    }
    if (!m)
      exit(1);
    CHECK(m->len == 1000 && m->cap >= 1000 && total(m) == 999 * 1000 / 2);
    struct item *_Nullable x = marks_at(a, m, 7);
    CHECK(x != NULL && x->val == 7 && marks_at(a, m, 1000) == NULL);
    arena_reset(a);
  }
  arena_free(a);
  return 0;
}
