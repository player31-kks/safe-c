/* arena.h: a bump arena. Blocks are handed out in order and all end together.

     struct arena *_Owned _Nullable a = arena_new(1 << 16);   bytes in the first chunk; null if no memory
     struct node *_Nullable n = ARENA_ALLOC(a, struct node);  a zeroed block; null if no memory
     void *_Nullable b = arena_alloc(a, 100, 8);              100 bytes aligned to 8 (a power of two)
     arena_reset(a);                    ends every block; keeps the newest chunk for the next ones
     arena_free(a);                     ends every block and frees the arena

   A block is a borrow of the arena (_In_pool): it stays valid while more
   blocks are allocated, and ends at arena_reset or arena_free. Nodes link to
   each other with _In_pool fields, and a function that allocates takes the
   arena and returns _In_pool_of(a). The arena grows by adding chunks, never
   by moving one, which is what keeps earlier blocks valid. Blocks hold no
   owners: a reset or free does not free what they point to.

   arena_alloc, arena_reset and arena_free are __unsafe: the checker cannot see
   that bumping an offset hands out blocks that do not overlap, or that a
   reset ends nothing but the blocks. Their contract is the API above. One
   line each in arena_str and ARENA_REFS is __unsafe too: it sets the const
   length of a fresh block that nothing else points to. */
#ifndef SAFEC_ARENA_H
#define SAFEC_ARENA_H
#include "safec.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct arena_chunk_ {
  struct arena_chunk_ *_Owned _Nullable prev;
  size_t cap, used;
  unsigned char *_Owned _Nullable __counted_by(cap) mem;
  size_t dirty; /* bytes from the start that may not be zero (written before a reset) */
};
/* Read nothing here: the fields belong to the functions below. */
struct arena {
  struct arena_chunk_ *_Owned _Nullable head_;
  size_t next_cap_;
};

static inline struct arena *_Owned _Nullable arena_new(size_t bytes_hint) {
  struct arena *_Owned _Nullable a = calloc(1, sizeof(struct arena));
  if (a)
    a->next_cap_ = bytes_hint ? bytes_hint : 4096;
  return a;
}

/* __unsafe: a new chunk is taken when the head one has no room (its blocks
   stay where they are), and the next chunk is twice as big, so a long build
   allocates O(log n) times. Chunks come from calloc, and a block below the
   chunk's dirty mark (bytes used before a reset) is zeroed as it is handed
   out, so every block starts as zero bytes and a reset costs nothing per byte. */
__attribute__((malloc, alloc_size(2))) __unsafe static inline void *_Nullable _In_pool _Zeroed
arena_alloc(struct arena *a, size_t size, size_t align) {
  if (align == 0 || (align & (align - 1)) || size > SIZE_MAX / 4 || align > SIZE_MAX / 4)
    return NULL;
  struct arena_chunk_ *c = a->head_;
  /* Room in the head chunk (one whose fields were changed by hand counts as full). */
  if (c && c->mem && c->used <= c->cap) {
    /* Chunks come from calloc, aligned for any type, so up to that an offset
       alignment is an address alignment (and align is a constant here). */
    size_t at = align <= _Alignof(max_align_t)
                    ? (c->used + align - 1) & ~(align - 1)
                    : c->used + ((size_t)(-((uintptr_t)c->mem + c->used)) & (align - 1));
    if (at >= c->used && at <= c->cap && c->cap - at >= size) {
      unsigned char *p = c->mem + at;
      c->used = at + size;
      if (at < c->dirty)
        memset(p, 0, size);
      return p;
    }
  }
  /* A new chunk, at least twice the last. */
  size_t cap = a->next_cap_, need = size + align - 1;
  if (cap < need)
    cap = need;
  struct arena_chunk_ *nc = malloc(sizeof *nc);
  if (!nc)
    return NULL;
  unsigned char *m = calloc(cap ? cap : 1, 1);
  if (!m) {
    free(nc);
    return NULL;
  }
  _Set(nc->mem, nc->cap, m, cap);
  nc->dirty = 0;
  nc->prev = a->head_;
  a->head_ = nc;
  a->next_cap_ = cap > SIZE_MAX / 8 ? cap : cap * 2;
  size_t pad = (size_t)(-(uintptr_t)m) & (align - 1);
  nc->used = pad + size;
  return m + pad;
}

#define ARENA_ALLOC(a, T) arena_alloc((a), sizeof(T), _Alignof(T))

/* Bytes copied into the arena with their length, for a node to point to:
     struct arena_str *_Nullable s = arena_str(a, p, n);   s->len, s->b[i]
   A block like any other: it ends at arena_reset or arena_free. */
struct arena_str {
  const uint32_t len;
  char b[] __counted_by(len);
};
static inline struct arena_str *_Nullable _In_pool_of(a)
arena_str(struct arena *a, const char *__counted_by(n) s, size_t n) {
  if (n > UINT32_MAX)
    return NULL;
  struct arena_str *_Nullable r = arena_alloc(a, sizeof(struct arena_str) + n, _Alignof(struct arena_str));
  if (!r)
    return NULL;
  /* __unsafe: len is const so that no one can change it under r->b; this
     sets it once, in a fresh block nothing else points to. */
  __unsafe { *(uint32_t *)&r->len = (uint32_t)n; }
  memcpy(r->b, s, n);
  return r;
}

/* __unsafe: frees every chunk but the newest (the biggest) and marks how much
   of it is dirty, for arena_alloc to zero; the caller's blocks end at the
   call (_Resets_pool). */
__unsafe static inline void arena_reset(struct arena *_Resets_pool a) {
  struct arena_chunk_ *keep = a->head_;
  if (!keep)
    return;
  struct arena_chunk_ *c = keep->prev;
  while (c) {
    struct arena_chunk_ *p = c->prev;
    free(c->mem);
    free(c);
    c = p;
  }
  keep->prev = NULL;
  if (keep->used > keep->dirty)
    keep->dirty = keep->used;
  keep->used = 0;
}

/* __unsafe: walks the chunk list freeing each; a loop that moves an owned list
   head along is more than the checker follows. */
__unsafe static inline void arena_free(struct arena *_Owned a) {
  struct arena_chunk_ *c = a->head_;
  while (c) {
    struct arena_chunk_ *p = c->prev;
    free(c->mem);
    free(c);
    c = p;
  }
  free(a);
}


/* A growing array of pointers to blocks, itself a block of the same arena:
     ARENA_REFS(marks, struct item)     defines struct marks and these:
     struct marks *_Nullable m = NULL;
     m = marks_add(a, m, it);           null if no memory
     struct item *_Nullable x = marks_at(a, m, 0);  null past the end
     for (size_t i = 0; i < m->len && i < m->cap; i++) ... m->v[i].p ...
   Growing allocates a bigger block and copies the pointers into it; the old
   block stays valid until the arena resets, so nothing points to freed
   memory. Every pointer in it, and the array, end at arena_reset or
   arena_free. */
#define ARENA_REFS(name, T)                                                     \
  struct name##_ref { T *_Nullable _In_pool p; };                               \
  struct name { const size_t cap; size_t len; struct name##_ref v[] __counted_by(cap); }; \
  static inline struct name *_Nullable _In_pool_of(a)                           \
  name##_grow_(struct arena *a, const struct name *_Nullable _In_pool_of(a) old) { \
    size_t len = old ? old->len : 0;                                            \
    if (len > SIZE_MAX / 4 / sizeof(struct name##_ref))                         \
      return NULL;                                                              \
    size_t cap = len * 2 + 8;                                                   \
    struct name *_Nullable n = arena_alloc(a, sizeof(struct name) + cap * sizeof(struct name##_ref), \
                                           _Alignof(struct name));             \
    if (!n)                                                                     \
      return NULL;                                                              \
    /* __unsafe: cap is const so no one can change it under v; this sets it  \
       once, in a fresh block nothing else points to. */                       \
    __unsafe { *(size_t *)&n->cap = cap; }                                      \
    /* (field by field: the checker refuses a whole-struct copy here) */       \
    for (size_t i = 0; old && i < len && i < old->cap && i < n->cap; i++)       \
      n->v[i].p = old->v[i].p;                                                  \
    n->len = len;                                                               \
    return n;                                                                   \
  }                                                                             \
  static inline struct name *_Nullable _In_pool_of(a)                           \
  name##_add(struct arena *a, struct name *_Nullable _In_pool_of(a) v, T *_In_pool_of(a) x) { \
    if (v && v->len < v->cap) {                                                 \
      v->v[v->len].p = x;                                                       \
      v->len++;                                                                 \
      return v;                                                                 \
    }                                                                           \
    struct name *_Nullable w = name##_grow_(a, v);                              \
    if (!w || w->len >= w->cap)                                                 \
      return NULL;                                                              \
    w->v[w->len].p = x;                                                         \
    w->len++;                                                                   \
    return w;                                                                   \
  }                                                                             \
  static inline T *_Nullable _In_pool_of(a) name##_at(struct arena *a, const struct name *_In_pool_of(a) v, size_t i) { \
    if (i >= v->len || i >= v->cap)                                             \
      return NULL;                                                              \
    return v->v[i].p;                                                           \
  }                                                                             \
  struct name##_needs_a_semicolon
#endif
