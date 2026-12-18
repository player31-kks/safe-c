// What an '_In_pool_of(p)' field may not do: hold a block of another pool,
// or of the same field reached through another pointer; outlive '_Take' of
// its owner or a reset; and what '_Resets_pool' ends.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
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
void note(int x);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

typedef struct { size_t state_length; } h2c_t;
typedef struct {
  ngx_pool_t *_Owned _Nullable pool;
  h2c_t *_Nullable _In_pool_of(pool) data;
} conn_t;
typedef struct { ngx_pool_t *_In_pool pool; } holder_t;

void other_pool(conn_t *c, ngx_pool_t *other) {
  c->data = ngx_pcalloc(other, sizeof(h2c_t)); // expected-error {{this pointer is stored in 'data', which points into the pool 'c->pool', but it is not known to be a block of that pool, and its own pool may be freed first; copy it into the pool 'c->pool' with that pool's allocator}}
}

// 'c1' may be 'c2': the block is named through 'c2'.
void aliased(conn_t *c1, conn_t *c2) {
  if (!c2->pool)
    return;
  c1->data = ngx_pcalloc(c2->pool, sizeof(h2c_t)); // expected-error {{this pointer is stored in 'data', which points into the pool 'c1->pool', but it is not known to be a block of that pool, and its own pool may be freed first; copy it into the pool 'c1->pool' with that pool's allocator}}
}

void not_nulled(conn_t *c) {
  ngx_pool_t *_Owned _Nullable pool = _Take(c->pool); // expected-error {{'c->data' points into the pool 'c->pool' held, which '_Take' emptied; set 'c->data' to null right after, before any call, branch or return}}
  if (pool)
    ngx_destroy_pool(pool);
  c->data = NULL;
}

void after_call(conn_t *c) {
  ngx_pool_t *_Owned _Nullable pool = _Take(c->pool); // expected-error {{'c->data' points into the pool 'c->pool' held, which '_Take' emptied; set 'c->data' to null right after, before any call, branch or return}}
  note(1);
  c->data = NULL;
  if (pool)
    ngx_destroy_pool(pool);
}

void reset_not_nulled(conn_t *c) {
  if (!c->pool)
    return;
  ngx_reset_pool(c->pool); // expected-error {{'c->data' points into the pool 'c->pool' held, which 'ngx_reset_pool' reset; set 'c->data' to null right after, before any call, branch or return}}
}

// A read of the field ends with the pool.
size_t read_then_close(conn_t *c) {
  h2c_t *_Nullable h2c = c->data; // expected-note {{'h2c' points into what 'c' owns from here}}
  ngx_pool_t *_Owned _Nullable pool = _Take(c->pool); // expected-note {{'_Take' may change what 'c' owns, which can move or free what 'h2c' points to}}
  c->data = NULL;
  if (pool)
    ngx_destroy_pool(pool);
  return h2c ? h2c->state_length : 0; // expected-error {{'h2c' is tested after '_Take' on line 67}} expected-note {{get 'h2c' again from 'c' after '_Take'}}
}

int reset_then_use(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 0;
  u_char *p = ngx_palloc(pool, 4); // expected-note {{'p' points into what 'pool' owns from here}}
  ngx_reset_pool(pool); // expected-note {{'ngx_reset_pool' may change what 'pool' owns, which can move or free what 'p' points to}}
  int n = p ? p[0] : 0; // expected-error {{'p' is tested after the call to 'ngx_reset_pool' on line 79}} expected-note {{get 'p' again from 'pool' after the call}}
  ngx_destroy_pool(pool);
  return n;
}

// A reset takes the pool's owner, not a borrow of it.
void reset_borrow(holder_t *h) {
  ngx_reset_pool(h->pool); // expected-error {{'ngx_reset_pool' resets the pool it is given, ending every block of it; pass the pool's owner (an '_Owned' variable or an owning field), not a borrow of it}}
}

void reset_param(ngx_pool_t *pool) {
  ngx_reset_pool(pool); // expected-error {{'ngx_reset_pool' resets the pool it is given, ending every block of it; pass the pool's owner (an '_Owned' variable or an owning field), not a borrow of it}}
}

// Read before it is nulled: the read hangs from 'c', not from the owner that
// is destroyed next.
void read_between(conn_t *c) {
  ngx_pool_t *_Owned _Nullable pool = _Take(c->pool); // expected-error {{'c->data' points into the pool 'c->pool' held, which '_Take' emptied; set 'c->data' to null right after, before any call, branch or return}}
  h2c_t *_Nullable h = c->data;
  c->data = NULL;
  if (pool)
    ngx_destroy_pool(pool);
  if (h)
    h->state_length = 1;
}
