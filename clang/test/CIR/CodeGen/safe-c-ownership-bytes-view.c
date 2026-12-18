// A pointer to bytes seen as a struct any bytes are a value of (numbers at
// every depth, no 'bool' or enum, alignment 1), and back: the view borrows
// from where the bytes live and is never an owner (safe-c-lean POOLS.md,
// casts). Anything else keeps the cast error.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify=sema -DSEMA %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define __counted_by(n) __attribute__((counted_by(n)))
typedef unsigned long size_t;
typedef unsigned char u_char;
typedef unsigned int uint32_t;
void *_Nullable malloc(size_t n);
void free(void *_Nullable p);
typedef struct ngx_pool_large_s ngx_pool_large_t;
struct ngx_pool_large_s { ngx_pool_large_t *_Owned _Nullable next; };
typedef struct { ngx_pool_large_t *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
u_char *_Nullable _In_pool ngx_palloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

typedef struct { u_char size[4]; u_char name[4]; } hdr_t;
typedef struct { u_char version[1]; u_char flags[3]; hdr_t inner[2]; char c; signed char s; } nested_t;
typedef struct { u_char value[4]; } u32_t;
typedef struct { _Bool b; u_char pad[3]; } bool_t;
enum __attribute__((packed)) color { RED, GREEN };
typedef struct { enum color c; } enum_t;
typedef struct { _BitInt(8) i; } bitint_t;
typedef struct { uint32_t n; } aligned_t;
union bytes_or_int { u_char b[4]; char c[4]; };
typedef struct { union bytes_or_int u; } union_t;

static uint32_t get32(const u_char *__counted_by(4) p) { return (uint32_t)p[0] << 24 | (uint32_t)p[3]; }

// mp4: an atom header read and written in a pool's buffer.
uint32_t pool_atom(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 0;
  uint32_t n = 0;
  u_char *buf = ngx_palloc(pool, 64);
  if (buf) {
    hdr_t *h = (hdr_t *)buf;
    h->name[0] = 'm';
    ((u_char *)h)[5] = 'o';
    nested_t *e = (nested_t *)(buf + 8);
    u32_t *entry = (u32_t *)e->inner[1].size;
    n = get32(h->size) + get32(entry->value) + e->version[0];
  }
  ngx_destroy_pool(pool);
  return n;
}

// Bytes of a local, of a parameter and of a malloc'd block (borrowed from
// its owner), seen as a struct and back.
uint32_t local_bytes(const u_char *__counted_by(8) in) {
  u_char a[8] = {0};
  hdr_t *h = (hdr_t *)a;
  const hdr_t *i = (const hdr_t *)in;
  u_char *back = (u_char *)h;
  u_char *_Owned _Nullable m = malloc(8);
  uint32_t r = get32(h->size) + get32(i->name) + back[4];
  if (m) {
    u_char *mb = m;
    hdr_t *mh = (hdr_t *)mb;
    r += mh->size[0];
    free(m);
  }
  return r;
}

// A view into a pool block is gone with the pool.
uint32_t after_destroy(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 0;
  u_char *buf = ngx_palloc(pool, 8);
  if (!buf) {
    ngx_destroy_pool(pool);
    return 0;
  }
  hdr_t *h = (hdr_t *)buf; // expected-note {{'h' points into what 'pool' owns from here}}
  ngx_destroy_pool(pool); // expected-note {{'pool' is passed to 'ngx_destroy_pool' here}}
  return h->size[0]; // expected-error {{'h' is used after it was passed to 'ngx_destroy_pool' on line 85}}
}

#ifdef SEMA
typedef struct { u_char *_Owned p; } ptr_t;
// Sema refuses a pointer, a 'bool' and alignment above 1 before ownership
// runs; the ownership rule refuses them too (bytesStruct).
void sema_refused(u_char *__counted_by(n) buf, size_t n) {
  ptr_t *p = (ptr_t *)buf;         // sema-error {{can treat memory as the wrong type}} sema-error {{needs stricter alignment}} sema-note {{a pointer cast is allowed}}
  bool_t *b = (bool_t *)buf;       // sema-error {{can treat memory as the wrong type}} sema-note {{a pointer cast is allowed}}
  aligned_t *a = (aligned_t *)buf; // sema-error {{needs stricter alignment}}
  (void)p; (void)b; (void)a;
}
#else
// Patterns that are not values (an enum, a '_BitInt'), and a union.
void refused_enum(u_char *__counted_by(n) buf, size_t n) {
  enum_t *e = (enum_t *)buf; // expected-error {{a pointer cast has no ownership rule}} expected-error {{a pointer conversion between different types has no ownership rule}}
  (void)e;
}
void refused_bitint(u_char *__counted_by(n) buf, size_t n) {
  bitint_t *i = (bitint_t *)buf; // expected-error {{a pointer cast has no ownership rule}} expected-error {{a pointer conversion between different types has no ownership rule}}
  (void)i;
}
void refused_union(u_char *__counted_by(n) buf, size_t n) {
  union_t *u = (union_t *)buf; // expected-error {{a pointer cast has no ownership rule}} expected-error {{a pointer conversion between different types has no ownership rule}}
  (void)u;
}

// A view of an owner's bytes borrows from the owner: it ends when the owner
// is freed. The view is never an owner itself: not cast to one, not freed.
void owner_bytes(void) {
  u_char *_Owned _Nullable m = malloc(8);
  if (!m)
    return;
  hdr_t *h = (hdr_t *)m; // expected-note {{points into what}}
  h->size[0] = 1;
  free(m); // expected-note {{freed here}}
  h->size[1] = 2; // expected-error {{}}
}
void owner_result(u_char *__counted_by(n) buf, size_t n) {
  hdr_t *_Owned o = (hdr_t *_Owned)buf; // expected-error {{a pointer cast has no ownership rule}} expected-error {{moved: this is a borrow, not an owner}}
  free(o);
}
void free_view(u_char *__counted_by(n) buf, size_t n) {
  hdr_t *h = (hdr_t *)buf;
  free(h); // expected-error {{freed: this is a borrow, not an owner}}
}
#endif
// sema-note@* {{above stopped the ownership check}}
