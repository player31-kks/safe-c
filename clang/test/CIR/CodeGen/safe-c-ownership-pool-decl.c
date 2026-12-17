// '_In_pool' is said only of an allocator ('malloc') whose body nothing
// checks, and '_Zeroed' only beside it.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool __attribute__((annotate("safec_in_pool")))
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define __unsafe [[clang::suppress("safe-c")]]
typedef unsigned long size_t;
typedef unsigned char u_char;
typedef struct { u_char *_Owned _Nullable last; } pool_t;

// Not an allocator: it could return a block it handed out before.
u_char *_Nullable _In_pool not_alloc(pool_t *pool, size_t n); // expected-error {{an '_In_pool' result is a fresh block only from an allocator; declare the function '__attribute__((malloc))'}}

u_char *_Owned _Nullable _In_pool owned(pool_t *pool, size_t n) __attribute__((malloc, alloc_size(2))); // expected-error {{an '_In_pool' result is a pointer that is not '_Owned', '_Static' or '_Unchecked': a borrow of the pool}}

u_char *_Nullable _In_pool no_pool(size_t n) __attribute__((malloc, alloc_size(1))); // expected-error {{an '_In_pool' allocator's first pointer parameter is the pool the block comes from}}

u_char *_Nullable _Zeroed zeroed(pool_t *pool, size_t n); // expected-error {{'_Zeroed' is said of an '_In_pool' allocator's result}}

// Trusted, so its body is the pool's contract, and its '__unsafe' is needed. (A
// checked body is refused before this: Sema holds an 'alloc_size' body to
// returning fresh memory.)
u_char *_Nullable _In_pool trusted(pool_t *pool, size_t n) __attribute__((malloc, alloc_size(2)));
__unsafe u_char *_Nullable _In_pool trusted(pool_t *pool, size_t n) {
  (void)n;
  return pool->last;
}
