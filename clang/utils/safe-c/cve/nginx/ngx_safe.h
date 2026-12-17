/* ngx_safe.h: nginx's pool and buffer as a porter writes them in Safe C (README.md, "The pool").
   The pool owns every block it hands out, and ngx_palloc returns a borrow of the pool: a pointer the checker ends
   when the pool is destroyed or changed, but not by another ngx_palloc ('_In_pool'). Blocks are bytes (u_char), with
   their size, or one struct from ngx_pcalloc; the struct that owns a pool keeps such a struct in an _In_pool_of field
   (h2c, qc), nulled with the pool. A buffer is a _View (start and size) with positions as offsets, since a pointer kept in a
   field is refused unless it owns what it points to. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u_char;
typedef intptr_t ngx_int_t;
typedef uintptr_t ngx_uint_t;
#define NGX_OK 0
#define NGX_ERROR -1
#define NGX_DECLINED -5

typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s {
  ngx_pool_large_t *_Owned _Nullable next;
  size_t size;
  u_char *_Owned _Nullable __counted_by(size) alloc;
};
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;

static ngx_pool_t *_Owned _Nullable ngx_create_pool(void) { return calloc(1, sizeof(ngx_pool_t)); }

/* A pool allocator: each block is a borrow of the pool, and a later ngx_palloc keeps it. Nothing checks that the
   body hands out a new block and frees none, so it is '__unsafe'. */
static u_char *_Nullable __counted_by(size) _In_pool ngx_palloc(ngx_pool_t *pool, size_t size)
    __attribute__((malloc, alloc_size(2)));
__unsafe static u_char *_Nullable __counted_by(size) _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) {
  ngx_pool_large_t *_Owned _Nullable l = calloc(1, sizeof *l);
  if (!l) return NULL;
  u_char *_Owned _Nullable p = malloc(size);
  if (!p) { free(l); return NULL; }
  l->alloc = p;
  l->size = size;
  l->next = _Take(pool->large);
  pool->large = l;
  return pool->large->alloc;
}

/* A zeroed block, which may be given one struct type. */
static void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
__unsafe static void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) {
  u_char *_Nullable p = ngx_palloc(pool, size);
  if (p) memset(p, 0, size);
  return p;
}

static void ngx_destroy_pool(ngx_pool_t *_Owned pool) {
  for (;;) {
    ngx_pool_large_t *_Owned _Nullable l = _Take(pool->large);
    if (!l) break;
    pool->large = _Take(l->next);
    free(_Take(l->alloc));
    free(l);
  }
  free(pool);
}

typedef struct _View { u_char *__counted_by(size) start; size_t size; size_t pos, last; } ngx_buf_t;
