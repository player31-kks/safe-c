// '_In_pool_of(p)' names an '_Owned' sibling and is '_Nullable'.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
typedef struct pool pool_t;
typedef struct { int x; } sess_t;
struct ok { pool_t *_Owned _Nullable pool; sess_t *_Nullable _In_pool_of(pool) data; };
struct borrowed { pool_t *pool; sess_t *_Nullable _In_pool_of(pool) data; }; // expected-error {{'pool' stores a borrow, which nothing can end when its owner does; mark the struct '_View' if it only lives in locals and parameters, declare the field '_Owned' if it frees what it points to, '_Static' if it points to a literal or a global, or keep an index}} expected-error {{'_In_pool_of(p)' names a field of the same struct that owns the pool: 'T *_Owned _Nullable p'}}
struct missing { pool_t *_Owned _Nullable pool; sess_t *_Nullable _In_pool_of(pol) data; }; // expected-error {{'_In_pool_of(p)' names a field of the same struct that owns the pool: 'T *_Owned _Nullable p'}}
struct nonnull { pool_t *_Owned _Nullable pool; sess_t *_In_pool_of(pool) data; }; // expected-error {{an '_In_pool_of' field is null while its pool is gone; declare it '_Nullable'}}
