// '_In_pool' fields: a struct in a pool keeps pointers to other blocks of the
// same pool, as nginx's buffers and chain links do. Each store names the pool
// on both sides: an owner variable, an owning field ('c->pool'), or the pool a
// parameter is in.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
typedef unsigned long size_t;
typedef unsigned char u_char;
#define NULL ((void *)0)
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

typedef struct ngx_buf_s { u_char *_Nullable _In_pool pos; u_char *_Nullable _In_pool last; } ngx_buf_t;
typedef struct ngx_chain_s ngx_chain_t;
struct ngx_chain_s { ngx_buf_t *_Nullable _In_pool buf; ngx_chain_t *_Nullable _In_pool next; };
// The pool's handle kept in the struct, as 'r->pool' is: a borrow of the
// pool, so blocks allocated through it are in the pool the struct is in.
typedef struct {
  ngx_pool_t *_In_pool pool;
  u_char *_Nullable _In_pool buffer;
  u_char *_Nullable _In_pool pos;
  ngx_chain_t *_Nullable _In_pool out;
  ngx_chain_t first;
} file_t;
struct conn { ngx_pool_t *_Owned _Nullable pool; };

// Blocks of one local pool stored into a struct of that pool, and read back
// after another allocation.
int local_pool(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  ngx_buf_t *b = ngx_pcalloc(pool, sizeof *b);
  u_char *p = ngx_palloc(pool, 16);
  int n = 0;
  if (b && p) {
    b->pos = p;
    b->last = p + 16;
    u_char *q = ngx_palloc(pool, 8);
    u_char *pos = b->pos;
    if (pos && q)
      n = pos[0] + q[0];
    b->pos = NULL;
  }
  ngx_destroy_pool(pool);
  return n;
}

// A list built from links of one pool, with a tail pointer.
int list(int k) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  ngx_chain_t *head = ngx_pcalloc(pool, sizeof *head);
  int n = 0;
  if (head) {
    ngx_chain_t *tail = head;
    for (int i = 0; i < k; i++) {
      ngx_chain_t *cl = ngx_pcalloc(pool, sizeof *cl);
      if (!cl)
        break;
      tail->next = cl;
      tail = cl;
      n++;
    }
  }
  ngx_destroy_pool(pool);
  return n;
}

// Through a parameter: the blocks come from the pool the struct is in.
int fill(file_t *f, size_t size) {
  if (f->buffer == NULL) {
    f->buffer = ngx_palloc(f->pool, size);
    if (f->buffer == NULL)
      return -1;
  }
  f->pos = f->buffer;
  f->out = &f->first;
  ngx_buf_t *b = ngx_pcalloc(f->pool, sizeof *b);
  if (!b)
    return -1;
  b->pos = f->buffer;
  f->first.buf = b;
  f->first.next = f->out->next;
  return 0;
}

// A pool owned by a field: what is allocated from 'c->pool' is in it.
int in_field(struct conn *c) {
  if (!c->pool)
    return 0;
  ngx_buf_t *b = ngx_pcalloc(c->pool, sizeof *b);
  u_char *p = ngx_palloc(c->pool, 4);
  if (!b || !p)
    return 0;
  b->pos = p;
  return 1;
}

// The same pool on both paths.
int joined(int k) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  ngx_buf_t *b = ngx_pcalloc(pool, sizeof *b);
  u_char *p = ngx_palloc(pool, 8);
  if (k)
    p = ngx_palloc(pool, 16);
  if (b && p)
    b->pos = p;
  ngx_destroy_pool(pool);
  return 0;
}
