// A local that starts null and is then only assigned blocks of pool 'a' (a
// list built in a loop) is null or a block of 'a': it may be stored in an
// '_In_pool' field of a block of 'a' and returned as '_In_pool_of(a)'. A
// local that may hold a block of another pool, or a pointer from anywhere
// else, still may not.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
#include <stddef.h>
struct arena;
void *_Nullable _In_pool _Zeroed arena_alloc(struct arena *a, size_t n) __attribute__((malloc, alloc_size(2)));
struct cell { int v; struct cell *_Nullable _In_pool next; };

struct cell *_Nullable _In_pool_of(a) build(struct arena *a, int n) {
  struct cell *_Nullable _In_pool_of(a) head = NULL;
  for (int i = 0; i < n; i++) {
    struct cell *_Nullable c = arena_alloc(a, sizeof *c);
    if (!c)
      return head;
    c->v = i;
    c->next = head;
    head = c;
  }
  return head;
}

// Assigned in a block whose variable is gone at the join.
struct cell *_Nullable _In_pool_of(a) maybe(struct arena *a, int n) {
  struct cell *_Nullable _In_pool_of(a) head = NULL;
  if (n) {
    struct cell *_Nullable c = arena_alloc(a, sizeof *c);
    head = c;
  }
  return head;
}

struct cell *_Nullable _In_pool_of(a) other_pool(struct arena *a, struct arena *b, int n) {
  struct cell *_Nullable _In_pool_of(a) head = NULL;
  for (int i = 0; i < n; i++) {
    struct cell *_Nullable c = arena_alloc(b, sizeof *c);
    if (!c)
      return NULL;
    head = c;
  }
  return head; // expected-error {{this function's result is '_In_pool_of(a)', so it returns null or a block of the pool 'a', and this value is not known to be one}}
}

struct cell *_Nullable _In_pool_of(a) unknown(struct arena *a, struct cell *x, int n) {
  struct cell *_Nullable _In_pool_of(a) head = NULL;
  if (n)
    head = x;
  return head; // expected-error {{this function's result is '_In_pool_of(a)', so it returns null or a block of the pool 'a', and this value is not known to be one}}
}

void store_other(struct arena *a, struct arena *b, int n) {
  struct cell *_Nullable h = NULL;
  struct cell *_Nullable d = arena_alloc(a, sizeof *d);
  if (n)
    h = arena_alloc(b, sizeof *h);
  if (d)
    d->next = h; // expected-error {{'h' is in the pool of parameter 'b', but the struct holding 'next' is in the pool of parameter 'a'}}
}
