// A tree with parent pointers, built by helpers inside one pool. Plain
// pointers, cycles (child -> parent -> child), no free per node: the pool
// ends them all at once, and only its owner can end it.
//   clang -fsafe-c demo.c && ./a.out
//   clang -fsanitize=address demo.c && ./a.out      (plain C, same source)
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

struct node {
  int value;
  int depth;
  struct node *_Nullable _In_pool parent;
  struct node *_Nullable _In_pool first_child;
  struct node *_Nullable _In_pool last_child;
  struct node *_Nullable _In_pool next_sibling;
};

static struct node *_Nullable _In_pool_of(p) add_child(struct pool *p, struct node *_In_pool_of(p) parent,
                                                       int value) {
  struct node *_Nullable n = pool_alloc(p, sizeof *n);
  if (!n)
    return NULL;
  n->value = value;
  n->depth = parent->depth + 1;
  n->parent = parent;
  struct node *_Nullable last = parent->last_child;
  if (last)
    last->next_sibling = n;
  else
    parent->first_child = n;
  parent->last_child = n;
  return n;
}

// Adds 'count' children under 'at', each with 'count - 1' children of its own.
static void grow(struct pool *p, struct node *_In_pool_of(p) at, int count) {
  for (int i = 0; i < count; i++) {
    struct node *_Nullable c = add_child(p, at, at->value * 10 + i + 1);
    if (c && count > 1)
      grow(p, c, count - 1);
  }
}

static void print_tree(struct node *n) {
  for (int i = 0; i < n->depth; i++)
    printf("  ");
  // The path back to the root, through the parent pointers.
  printf("%d (path:", n->value);
  for (struct node *_Nullable a = n; a; a = a->parent)
    printf(" %d", a->value);
  printf(")\n");
  for (struct node *_Nullable c = n->first_child; c; c = c->next_sibling)
    print_tree(c);
}

static int count(struct node *n) {
  int k = 1;
  for (struct node *_Nullable c = n->first_child; c; c = c->next_sibling)
    k += count(c);
  return k;
}

int main(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 1;
  struct node *_Nullable root = pool_alloc(p, sizeof *root);
  if (root) {
    grow(p, root, 3);
    struct node *_Nullable extra = add_child(p, root, 99);
    if (extra)
      add_child(p, extra, 990);
    print_tree(root);
    printf("%d nodes\n", count(root));
  }
  pool_destroy(p);
  return 0;
}
