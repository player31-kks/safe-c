// A pool allocator ('_In_pool' with 'malloc'): each block is a borrow of the
// pool, and allocating again from the pool keeps the blocks already handed out.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool __attribute__((annotate("safec_in_pool")))
#define _Zeroed __attribute__((annotate("safec_zeroed")))
typedef unsigned long size_t;
typedef unsigned char u_char;
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

struct sess { int id; unsigned len; };
struct conn { ngx_pool_t *_Owned _Nullable pool; };

static int first(u_char *p) { return p[0]; }
static void fill(struct sess *s, int id) { s->id = id; }

// Three live blocks from one pool, each used after the later allocations.
int three(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  u_char *p = ngx_palloc(pool, 8);
  u_char *q = ngx_palloc(pool, 8);
  u_char *r = ngx_palloc(pool, 8);
  int n = 0;
  if (p && q && r) {
    p[0] = 1;
    q[0] = 2;
    r[0] = 3;
    n = p[0] + q[0] + r[0];
  }
  ngx_destroy_pool(pool);
  return n;
}

// The typed allocation: a zeroed block becomes the one struct it is cast to.
int typed(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  struct sess *s = ngx_pcalloc(pool, sizeof *s);
  struct sess *t = ngx_pcalloc(pool, sizeof *t);
  int n = 0;
  if (s && t) {
    fill(s, 1);
    fill(t, 2);
    n = s->id + t->id;
  }
  ngx_destroy_pool(pool);
  return n;
}

// Blocks passed to functions, and a pointer into a block, kept across an
// allocation; the pool is a field of a struct the function was lent.
int passed(struct conn *c) {
  if (!c->pool)
    return 0;
  u_char *p = ngx_palloc(c->pool, 8);
  if (!p)
    return 0;
  u_char *mid = p + 4;
  u_char *q = ngx_palloc(c->pool, 8);
  int n = first(p) + mid[0];
  if (q)
    n += first(q);
  return n;
}

// On one path a block, on the other a block from the second call.
int joined(int k) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  u_char *p = ngx_palloc(pool, 8);
  if (k)
    p = ngx_palloc(pool, 16);
  u_char *q = ngx_palloc(pool, 8);
  int n = p && q ? first(p) + first(q) : 0;
  ngx_destroy_pool(pool);
  return n;
}
