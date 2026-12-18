// A pool's block takes one type, where the allocator's result is cast; a
// block already given a type, or held in a 'void *' variable, takes no other.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool __attribute__((annotate("safec_in_pool")))
#define _Zeroed __attribute__((annotate("safec_zeroed")))
typedef unsigned long size_t;
typedef struct { int *_Owned _Nullable large; } ngx_pool_t;
ngx_pool_t *_Owned _Nullable ngx_create_pool(void);
void ngx_destroy_pool(ngx_pool_t *_Owned pool);
void *_Nullable _In_pool _Zeroed ngx_pcalloc(ngx_pool_t *pool, size_t size) __attribute__((malloc, alloc_size(2)));

struct sess { int id; };
struct other { long v; };

int two_types(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  void *v = ngx_pcalloc(pool, 8);
  struct sess *s = v; // expected-error {{converting 'void *__bidi_indexable' to 'struct sess *__bidi_indexable' can treat memory as the wrong type}} expected-note {{keep the typed pointer instead of 'void *'}}
  struct other *o = v; // expected-error {{converting 'void *__bidi_indexable' to 'struct other *__bidi_indexable' can treat memory as the wrong type}} expected-note {{keep the typed pointer instead of 'void *'}}
  int n = s && o ? s->id : 0;
  ngx_destroy_pool(pool);
  return n;
}

int retyped(void) {
  ngx_pool_t *pool = ngx_create_pool();
  if (!pool)
    return 1;
  struct sess *s = ngx_pcalloc(pool, 8);
  struct other *o = (struct other *)(void *)s; // expected-error {{converting 'void *__bidi_indexable' to 'struct other *' can treat memory as the wrong type}} expected-note {{keep the typed pointer instead of 'void *'}}
  int n = s && o ? s->id : 0;
  ngx_destroy_pool(pool);
  return n;
}
// expected-note@* {{above stopped the ownership check}}
