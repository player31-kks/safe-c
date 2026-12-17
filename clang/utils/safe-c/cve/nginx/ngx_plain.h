/* ngx_plain.h: the parts of nginx's pool and buffer that the plain C reductions (bug.c) use, rewritten small.
   Every allocation is its own malloc on the pool's list (nginx does this for large ones), so ASan sees each block
   freed by ngx_destroy_pool. Cleanups run first, as in nginx. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef unsigned char u_char;
typedef intptr_t ngx_int_t;
typedef uintptr_t ngx_uint_t;
#define NGX_OK 0
#define NGX_ERROR -1
#define NGX_DECLINED -5

typedef struct { size_t len; u_char *data; } ngx_str_t;

typedef void (*ngx_pool_cleanup_pt)(void *data);
typedef struct ngx_pool_cleanup_s ngx_pool_cleanup_t;
struct ngx_pool_cleanup_s { ngx_pool_cleanup_pt handler; void *data; ngx_pool_cleanup_t *next; };
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *next; void *alloc; };
typedef struct { ngx_pool_large_t *large; ngx_pool_cleanup_t *cleanup; } ngx_pool_t;

static ngx_pool_t *ngx_create_pool(void) { return calloc(1, sizeof(ngx_pool_t)); }

static void *ngx_palloc(ngx_pool_t *pool, size_t size) {
  ngx_pool_large_t *l = malloc(sizeof *l);
  void *p = malloc(size);
  if (l == NULL || p == NULL) { free(l); free(p); return NULL; }
  l->alloc = p; l->next = pool->large; pool->large = l;
  return p;
}
static void *ngx_pcalloc(ngx_pool_t *pool, size_t size) {
  void *p = ngx_palloc(pool, size);
  if (p) memset(p, 0, size);
  return p;
}
static ngx_pool_cleanup_t *ngx_pool_cleanup_add(ngx_pool_t *p) {
  ngx_pool_cleanup_t *c = ngx_pcalloc(p, sizeof *c);
  if (c) { c->next = p->cleanup; p->cleanup = c; }
  return c;
}
static void ngx_destroy_pool(ngx_pool_t *pool) {
  for (ngx_pool_cleanup_t *c = pool->cleanup; c; c = c->next) if (c->handler) c->handler(c->data);
  for (ngx_pool_large_t *l = pool->large, *n; l; l = n) { n = l->next; free(l->alloc); free(l); }
  free(pool);
}

typedef struct { u_char *pos, *last, *start, *end; } ngx_buf_t;
static ngx_buf_t *ngx_create_temp_buf(ngx_pool_t *pool, size_t size) {
  ngx_buf_t *b = ngx_pcalloc(pool, sizeof *b);
  if (b == NULL) return NULL;
  b->start = ngx_palloc(pool, size);
  if (b->start == NULL) return NULL;
  b->pos = b->last = b->start; b->end = b->start + size;
  return b;
}
#define ngx_cpymem(dst, src, n) (((u_char *) memcpy(dst, src, n)) + (n))
