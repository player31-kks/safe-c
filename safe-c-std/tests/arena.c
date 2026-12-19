// Build from the repo root: build.noindex/bin/clang -fsafe-c -isysroot $(xcrun --show-sdk-path) safe-c-std/tests/arena.c -o /tmp/arena
/* A tree in a bump arena: built across many chunks, summed, reset, built again. */
#include "../arena.h"
#include <stdio.h>
/* (exit, not return: a failed check ends the test, with whatever it holds) */
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct node { long v; struct node *_Nullable _In_pool l, *_Nullable _In_pool r; };
struct big { long words[1000]; };

static struct node *_Nullable _In_pool_of(a) build(struct arena *a, int depth, long v) {
  struct node *_Nullable n = ARENA_ALLOC(a, struct node);
  if (!n)
    return NULL;
  CHECK(n->v == 0 && n->l == NULL && n->r == NULL); /* zeroed, after a reset too */
  n->v = v;
  if (depth) {
    n->l = build(a, depth - 1, v * 2);
    n->r = build(a, depth - 1, v * 2 + 1);
    CHECK(n->l != NULL && n->r != NULL);
  }
  return n;
}
static long sum(const struct node *n) {
  long s = n->v;
  if (n->l)
    s += sum(n->l);
  if (n->r)
    s += sum(n->r);
  return s;
}
static long expect(int depth) { /* the heap numbering 1 .. 2^(depth+1) - 1 */
  long k = (1L << (depth + 1)) - 1;
  return k * (k + 1) / 2;
}
int main(void) {
  struct arena *_Owned _Nullable a = arena_new(256); /* small, so the tree spans many chunks */
  if (!a)
    return 1;
  for (int round = 0; round < 3; round++) {
    struct node *_Nullable t = build(a, 14, 1);
    CHECK(t != NULL);
    if (t)
      CHECK(sum(t) == expect(14));
    /* a block bigger than any chunk so far */
    struct big *_Nullable b = ARENA_ALLOC(a, struct big);
    CHECK(b != NULL);
    if (b)
      b->words[999] = 7;
    unsigned char *_Nullable w = arena_alloc(a, 3, 64); /* past malloc's 16 */
    CHECK(w != NULL && ((uintptr_t)w & 63) == 0);
    CHECK(arena_alloc(a, 8, 3) == NULL && arena_alloc(a, 8, 0) == NULL); /* not a power of two */
    CHECK(arena_alloc(a, SIZE_MAX / 2, 8) == NULL);
    unsigned char *_Nullable c = arena_alloc(a, 1, 1);
    CHECK(c != NULL);
    struct node *_Nullable d = ARENA_ALLOC(a, struct node);
    CHECK(d != NULL && ((uintptr_t)d & (_Alignof(struct node) - 1)) == 0);
    if (t)
      CHECK(sum(t) == expect(14)); /* later blocks did not move or touch the tree */
    arena_reset(a);
  }
  struct node *_Nullable t = build(a, 3, 1);
  CHECK(t != NULL);
  if (t)
    CHECK(sum(t) == expect(3));
  /* bytes written before a reset read back as zero in new blocks of any size */
  arena_reset(a);
  unsigned char *_Nullable f = arena_alloc(a, 100, 1);
  CHECK(f != NULL);
  for (int i = 0; f && i < 100; i++)
    f[i] = 0xff;
  arena_reset(a);
  for (int k = 0; k < 4; k++) {
    unsigned char *_Nullable g = arena_alloc(a, 25, 1);
    CHECK(g != NULL);
    for (int i = 0; g && i < 25; i++)
      CHECK(g[i] == 0);
  }
  arena_free(a);
  puts("ok");
  return 0;
}
