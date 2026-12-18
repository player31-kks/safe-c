#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__SAFE_C__)
// Plain C: the Safe C marks mean nothing. (-fsafe-c includes safec.h itself.)
#define _Owned
#define _Unchecked
#define _In_pool
#define _In_pool_of(p)
#define _Zeroed
#define __unsafe
#define __single
#define __unsafe_indexable
#ifndef __unsafe_forge_single
#define __unsafe_forge_single(T, p) ((T)(p))
#define __unsafe_forge_bidi_indexable(T, p, n) ((T)(p))
#endif
#endif

// --- the pool: a bump allocator over a chain of chunks (trusted) ----------

struct chunk {
  struct chunk *_Unchecked _Nullable next;
  unsigned char *_Unchecked __unsafe_indexable mem;
};
struct pool {
  struct chunk *_Unchecked _Nullable chunks; // the first one is current
  size_t used, cap;
};

static struct pool *_Owned _Nullable pool_create(void) {
  struct pool *p = calloc(1, sizeof *p);
  return p;
}

__unsafe static void pool_destroy(struct pool *_Owned p) {
  struct chunk *_Unchecked _Nullable c = p->chunks;
  while (c) {
    struct chunk *_Unchecked _Nullable next = c->next;
    free(__unsafe_forge_single(void *, c->mem));
    free(__unsafe_forge_single(void *, c));
    c = next;
  }
  free(p);
}

// Every block is zeroed and aligned to 16 bytes.
__attribute__((malloc, alloc_size(2))) __unsafe static void *_Nullable _In_pool _Zeroed
pool_alloc(struct pool *p, size_t n) {
  n = (n + 15) & ~(size_t)15;
  if (!p->chunks || p->cap - p->used < n) {
    size_t cap = n > 4096 ? n : 4096;
    struct chunk *_Nullable c = calloc(1, sizeof *c);
    unsigned char *_Nullable mem = calloc(1, cap);
    if (!c || !mem) {
      free(c);
      free(mem);
      return NULL;
    }
    c->next = p->chunks;
    c->mem = mem;
    p->chunks = c;
    p->used = 0;
    p->cap = cap;
  }
  unsigned char *__unsafe_indexable r = p->chunks->mem + p->used;
  p->used += n;
  return __unsafe_forge_bidi_indexable(void *, r, n);
}

// --- the program: all safe -------------------------------------------------
// --- the program: all checked ----------------------------------------------

// A ring of tasks: a circular doubly linked list, so every node is reachable
// from every other (a cycle in both directions). Nodes point at each other
// with plain pointers; none of them owns another.
struct task {
  int id;
  struct task *_Nullable _In_pool next;
  struct task *_Nullable _In_pool prev;
};

// A new task in pool p, linked after 'at'. Both pointers are into p.
static struct task *_Nullable _In_pool_of(p) insert_after(struct pool *p,
                                                           struct task *_In_pool_of(p) at, int id) {
  struct task *_Nullable t = pool_alloc(p, sizeof *t);
  if (!t)
    return NULL;
  t->id = id;
  t->prev = at;
  t->next = at->next;
  if (at->next)
    at->next->prev = t;
  at->next = t;
  return t;
}

// Take 't' out of the ring. Nothing is freed: its memory goes with the pool.
static void unlink_task(struct pool *p, struct task *_In_pool_of(p) t) {
  if (t->prev)
    t->prev->next = t->next;
  if (t->next)
    t->next->prev = t->prev;
  t->next = t;
  t->prev = t;
}

static void print_ring(struct task *start, int laps) {
  struct task *_Nullable t = start;
  for (int i = 0; t && i < laps; i++, t = t->next)
    printf("%d ", t->id);
  printf("\n");
}

int main(void) {
  struct pool *_Owned _Nullable p = pool_create();
  if (!p)
    return 1;
  struct task *_Nullable head = pool_alloc(p, sizeof *head);
  if (!head) {
    pool_destroy(p);
    return 1;
  }
  head->id = 0;
  head->next = head; // a ring of one: the node points at itself
  head->prev = head;

  struct task *_Nullable at = head;
  for (int id = 1; at && id <= 4; id++)
    at = insert_after(p, at, id);
  print_ring(head, 10); // twice around: 0 1 2 3 4 0 1 2 3 4

  if (head->next) {
    struct task *_Nullable two = head->next->next;
    if (two)
      unlink_task(p, two);
  }
  print_ring(head, 8); // 0 1 3 4 0 1 3 4

#if BUG == 1
  // Use after free: the ring is read after its pool is gone.
  pool_destroy(p);
  print_ring(head, 5);
#elif BUG == 2
  // A task from a short-lived pool is linked into the long-lived ring. When
  // 'scratch' is destroyed, the ring keeps pointing at freed memory.
  struct pool *_Owned _Nullable scratch = pool_create();
  if (scratch) {
    struct task *_Nullable tmp = pool_alloc(scratch, sizeof *tmp);
    if (tmp)
      head->next = tmp;
    pool_destroy(scratch);
  }
  print_ring(head, 5);
  pool_destroy(p);
#elif BUG == 3
  // Freeing one task: the ring's other pointers to it would dangle.
  free(head);
  pool_destroy(p);
#else
  pool_destroy(p); // every task, the whole ring, freed at once
#endif
  return 0;
}
