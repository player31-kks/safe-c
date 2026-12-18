// What an '_In_pool' field may not hold: a block of another pool, anything
// in no pool (a local, a 'malloc' block, a literal), or a block whose pool
// differs by path; and a struct with such fields lives only in pool memory.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define _Take(p) __builtin_safec_take(p)
typedef unsigned long size_t;
typedef unsigned char u_char;
void *_Nullable malloc(size_t n);
void free(void *_Nullable p);
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

typedef struct { u_char *_Nullable _In_pool pos; const char *_Nullable _In_pool name; } buf_t;
typedef struct { ngx_pool_t *_In_pool pool; u_char *_Nullable _In_pool buffer; } file_t;
struct conn { ngx_pool_t *_Owned _Nullable pool; };
struct table { int n; };
buf_t *find(struct table *t);

// A block of a shorter-lived pool, stored where the longer one keeps it.
void two_pools(void) {
  ngx_pool_t *longer = ngx_create_pool();
  ngx_pool_t *shorter = ngx_create_pool();
  if (longer && shorter) {
    buf_t *b = ngx_pcalloc(longer, sizeof *b);
    u_char *p = ngx_palloc(shorter, 8);
    if (b && p)
      b->pos = p; // expected-error {{'p' is in the pool 'shorter', but the struct holding 'pos' is in the pool 'longer'; the pool 'shorter' may be freed first and leave 'pos' pointing at freed memory; allocate it from the struct's pool}}
  }
  if (shorter)
    ngx_destroy_pool(shorter);
  if (longer)
    ngx_destroy_pool(longer);
}

void wrong_param(file_t *f, ngx_pool_t *other) {
  f->buffer = ngx_palloc(other, 64); // expected-error {{this pointer is in the pool of parameter 'other', but the struct holding 'buffer' is in the pool of parameter 'f'; the pool of parameter 'other' may be freed first and leave 'buffer' pointing at freed memory; allocate it from the struct's pool}}
}

void heap(file_t *f) {
  u_char *_Owned _Nullable m = malloc(8);
  f->buffer = m; // expected-error {{'m' is not in a pool, so nothing keeps it as long as 'buffer' is; store a block of the struct's pool (its allocator's result, or a part of one) or null}}
  free(m);
}

void literal(file_t *f) {
  buf_t *b = ngx_pcalloc(f->pool, sizeof *b);
  if (b)
    b->name = "x"; // expected-error {{this pointer is not in a pool, so nothing keeps it as long as 'name' is; store a block of the struct's pool (its allocator's result, or a part of one) or null}}
}

// In one of two pools by path: both are owned by 't', in different fields.
struct two { ngx_pool_t *_Owned _Nullable a; ngx_pool_t *_Owned _Nullable b; };
void one_path(struct two *t, int k) {
  if (!t->a || !t->b)
    return;
  buf_t *bf = ngx_pcalloc(t->a, sizeof *bf);
  u_char *p = ngx_palloc(t->a, 8);
  if (k)
    p = ngx_palloc(t->b, 8);
  if (bf && p)
    bf->pos = p; // expected-error {{'p' is not in a pool, so nothing keeps it as long as 'pos' is; store a block of the struct's pool (its allocator's result, or a part of one) or null}}
}

// A struct whose pool the checker cannot name.
void unknown(struct table *t, file_t *f) {
  buf_t *b = find(t);
  b->pos = f->buffer; // expected-error {{the struct holding 'pos' is not known to be in a pool; write it through a block of a pool, a parameter, or another '_In_pool' field}}
}

// 'c' names another connection after the assignment, so 'c->pool' another pool.
void renamed(struct conn *c, struct conn *d) {
  if (!c->pool)
    return;
  u_char *p = ngx_palloc(c->pool, 8);
  c = d;
  if (!c->pool || !p)
    return;
  buf_t *b = ngx_pcalloc(c->pool, sizeof *b);
  if (b)
    b->pos = p; // expected-error {{'p' is not in a pool, so nothing keeps it as long as 'pos' is; store a block of the struct's pool (its allocator's result, or a part of one) or null}}
}

// A field read ends with its pool.
int after_destroy(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 0;
  buf_t *b = ngx_pcalloc(pool, sizeof *b);
  u_char *p = ngx_palloc(pool, 8);
  if (!b || !p) {
    ngx_destroy_pool(pool);
    return 0;
  }
  b->pos = p;
  u_char *pos = b->pos; // expected-note {{'pos' points into what 'pool' owns from here}}
  ngx_destroy_pool(pool); // expected-note {{'pool' is passed to 'ngx_destroy_pool' here}}
  return pos ? pos[0] : 0; // expected-error {{'pos' is tested after it was passed to 'ngx_destroy_pool' on line 105}}
}

// F2: a struct with '_In_pool' fields lives only in pool memory.
int local(void) {
  buf_t b = {0}; // expected-error {{a struct with '_In_pool' fields lives only in a pool's memory; allocate it with the pool's allocator and keep the pointer}}
  return b.pos ? 1 : 0;
}

void in_malloc(void) {
  buf_t *_Owned _Nullable b = malloc(sizeof(buf_t)); // expected-error {{a struct with '_In_pool' fields lives only in a pool's memory; allocate it with the pool's allocator}}
  free(b);
}

// A block is not moved out of the pool to be freed alone.
void take(file_t *f) {
  free(_Take(f->buffer)); // expected-error {{'_Take' moves an owner out of an '_Owned' field; an '_In_pool' field holds a borrow, which ends with its pool: set it to null}}
}
