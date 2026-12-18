// What a pool allocator's blocks still may not do: outlive the pool, escape
// it, be freed one by one, or take two types; and what still ends them.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool __attribute__((annotate("safec_in_pool")))
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define _Static [[clang::annotate_type("safec_static")]]
#define _Take(p) __builtin_safec_take(p)
typedef unsigned long size_t;
typedef unsigned char u_char;
void free(void *_Nullable);
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
void ngx_clear_pool(ngx_pool_t *pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool ngx_pnalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));



struct owns { int *_Owned _Nullable p; };
struct keep { u_char *_Owned _Nullable kept; };
struct conn { ngx_pool_t *_Owned _Nullable pool; };

int after_destroy(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  u_char *p = ngx_palloc(pool, 8); // expected-note {{'p' points into what 'pool' owns from here}}
  ngx_destroy_pool(pool); // expected-note {{'pool' is passed to 'ngx_destroy_pool' here}}
  return p ? p[0] : 0; // expected-error {{'p' is tested after it was passed to 'ngx_destroy_pool'}}
}

// Into an owner that outlives the pool.
void escapes(struct keep *k) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return;
  u_char *p = ngx_palloc(pool, 8);
  if (p) {
    free(_Take(k->kept));
    k->kept = p; // expected-error {{stored: this is a block of a pool, and other blocks may still point at it; a pool's blocks are freed together, by destroying the pool}}
  }
  ngx_destroy_pool(pool);
}

// Into a global: a global holds no pointer but through a '_Static' one.
void remember(const u_char *_Static s);
void escapes_global(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return;
  u_char *p = ngx_palloc(pool, 8);
  if (p)
    remember(p); // expected-error {{this parameter is '_Static': a literal or the address of a global}}
  ngx_destroy_pool(pool);
}

void freed(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return;
  u_char *p = ngx_palloc(pool, 8);
  free(p); // expected-error {{freed: this is a block of a pool, and other blocks may still point at it; a pool's blocks are freed together, by destroying the pool}}
  ngx_destroy_pool(pool);
}

int not_zeroed(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  struct owns *w = ngx_pnalloc(pool, sizeof *w); // expected-error {{memory that will hold pointers must start null; allocate it with a '_Zeroed' allocator}}
  ngx_destroy_pool(pool);
  return w ? 1 : 0;
}

int holds_owner(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  struct owns *w = ngx_pcalloc(pool, sizeof *w); // expected-error {{a block of a pool holds no owner, since destroying the pool frees nothing its fields own}}
  ngx_destroy_pool(pool);
  return w ? 1 : 0;
}

void destroy_borrowed(ngx_pool_t *pool) {
  ngx_destroy_pool(pool); // expected-error {{passed to 'ngx_destroy_pool': this is a borrow, not an owner}}
}

void destroy_field(struct conn *c) {
  if (c->pool)
    ngx_destroy_pool(c->pool); // expected-error {{this is a borrow, not an owner}}
}

// A call that is not the allocator may still free the blocks.
int after_clear(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  u_char *p = ngx_palloc(pool, 8); // expected-note {{'p' points into what 'pool' owns from here}}
  ngx_clear_pool(pool); // expected-note {{'ngx_clear_pool' may change what 'pool' owns}}
  int n = p ? p[0] : 0; // expected-error {{'p' is tested after the call to 'ngx_clear_pool'}} expected-note {{get 'p' again from 'pool' after the call}}
  ngx_destroy_pool(pool);
  return n;
}

// The allocator keeps blocks, not borrows of the pool's own fields.
int pool_field(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  ngx_pool_large_t *l = pool->large; // expected-note {{'l' points into what 'pool' owns from here}}
  u_char *p = ngx_palloc(pool, 8); // expected-note {{'ngx_palloc' may change what 'pool' owns}}
  int n = l ? 1 : 0; // expected-error {{'l' is tested after the call to 'ngx_palloc'}} expected-note {{get 'l' again from 'pool' after the call}}
  ngx_destroy_pool(pool);
  return n + (p ? 1 : 0);
}
