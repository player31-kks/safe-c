// '_In_pool_of(p)': a struct that owns a pool keeps a pointer into it, as an
// nginx connection keeps its h2c in 'c->pool'. The pointer is nulled with the
// owner, so a reader finds null, never a block of a pool that is gone.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Resets_pool [[clang::annotate_type("safec_resets_pool")]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define _Take(p) __builtin_safec_take(p)
#define NULL ((void *)0)
typedef unsigned long size_t;
typedef unsigned char u_char;
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
void ngx_reset_pool(ngx_pool_t *_Resets_pool pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

typedef struct { size_t state_length; } h2c_t;
typedef struct {
  ngx_pool_t *_Owned _Nullable pool;
  h2c_t *_Nullable _In_pool_of(pool) data;
  unsigned used;
} conn_t;
typedef struct { conn_t connections[2]; } cycle_t;

void close_connection(conn_t *c) {
  ngx_pool_t *_Owned _Nullable pool = _Take(c->pool);
  c->data = NULL;
  if (pool)
    ngx_destroy_pool(pool);
  c->used = 0;
}

int open_h2(cycle_t *cycle, int i) {
  conn_t *c = &cycle->connections[i];
  if (c->pool)
    return -1;
  c->pool = ngx_create_pool();
  if (!c->pool)
    return -1;
  h2c_t *_Nullable h2c = ngx_pcalloc(c->pool, sizeof(h2c_t));
  c->data = h2c;
  return 0;
}

// Read again after the call that may close it, and tested.
void state_headers(cycle_t *cycle, int i, size_t size) {
  close_connection(&cycle->connections[1]);
  h2c_t *_Nullable h2c = cycle->connections[i].data;
  if (!h2c)
    return;
  h2c->state_length = size;
}

// A reset keeps the pool: blocks allocated after it are used.
int reset(conn_t *c) {
  if (!c->pool)
    return 0;
  ngx_reset_pool(c->pool);
  c->data = NULL;
  u_char *p = ngx_palloc(c->pool, 4);
  return p ? p[0] : 0;
}

int reset_local(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 0;
  ngx_reset_pool(pool);
  u_char *p = ngx_palloc(pool, 4);
  int n = p ? p[0] : 0;
  ngx_destroy_pool(pool);
  return n;
}
