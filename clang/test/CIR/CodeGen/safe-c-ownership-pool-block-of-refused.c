// What '_In_pool_of(f)' with 'f' a block does not allow: an argument from
// another pool or from no pool, a block for 'f' from a pool other than the
// argument's, a broken link in a chain of tags, a store or a result in the
// wrong pool, and tags that name each other or no parameter.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -DDECL -verify=decl %s
// A file with an error in a declaration is not checked further, so those are
// under DECL.
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Static [[clang::annotate_type("safec_static")]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define NULL ((void *)0)
typedef unsigned long size_t;
struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

// nginx mp4: a file, its traks and its buffers are blocks of one pool.
struct buf { int n; struct buf *_Nullable _In_pool next; };
struct trak { int k; struct buf *_Nullable _In_pool out; };
struct file { int len; struct buf *_Nullable _In_pool cur; struct trak *_Nullable _In_pool trak; };
struct raw { int n; };

static void set_cur(struct file *f, struct buf *_In_pool_of(f) b) { f->cur = b; }
static void put_raw(struct file *f, struct raw *_In_pool_of(f) r) { r->n = f->len; }
static void chain(struct trak *_In_pool_of(f) t, struct file *f, struct buf *_In_pool_of(t) b) { t->out = b; f->cur = b; }

#ifndef DECL
// A buffer of another pool: 'q' could be destroyed while 'f->cur' points into it.
void other_pool(void) {
  struct pool *_Nullable p = pool_create();
  struct pool *_Nullable q = pool_create();
  if (p && q) {
    struct file *_Nullable f = pool_alloc(p, sizeof *f);
    struct buf *_Nullable b = pool_alloc(q, sizeof *b);
    if (f && b)
      set_cur(f, b); // expected-error {{'b' is in the pool 'q', but argument 2 of 'set_cur' is '_In_pool_of(f)', so it must be in the pool of the block passed as 'f', which is the pool 'p'; the pool 'q' may be freed first, so allocate 'b' from the pool 'p'}}
  }
  if (p)
    pool_destroy(p);
  if (q)
    pool_destroy(q);
}

// A local is in no pool.
void not_in_pool(struct file *f) {
  struct raw lr = {0};
  put_raw(f, &lr); // expected-error {{'lr' is not known to be in a pool, but argument 2 of 'put_raw' is '_In_pool_of(f)', so it must be in the pool of the block passed as 'f', which is the pool of parameter 'f'; allocate it from the pool of parameter 'f'}}
}

// The block passed for 'f' is not of the pool 'x' is in.
void not_that_block(struct pool *p, struct file *g, struct buf *_In_pool_of(p) x) {
  set_cur(g, x); // expected-error {{'x' is in the pool of parameter 'p', but argument 2 of 'set_cur' is '_In_pool_of(f)', so it must be in the pool of the block passed as 'f', which is the pool of parameter 'g'; the pool of parameter 'p' may be freed first, so allocate 'x' from the pool of parameter 'g'}}
}

// Chains: each link is checked against the argument it names.
void chain_middle(struct pool *p, struct pool *q, struct file *_In_pool_of(p) f,
                  struct trak *_In_pool_of(q) t, struct buf *_In_pool_of(p) b) {
  chain(t, f, b); // expected-error {{'t' is in the pool of parameter 'q', but argument 1 of 'chain' is '_In_pool_of(f)', so it must be in the pool of the block passed as 'f', which is the pool of parameter 'p'; the pool of parameter 'q' may be freed first, so allocate 't' from the pool of parameter 'p'}}
}
void chain_end(struct pool *p, struct pool *q, struct file *_In_pool_of(p) f,
               struct trak *_In_pool_of(p) t, struct buf *_In_pool_of(q) b) {
  chain(t, f, b); // expected-error {{'b' is in the pool of parameter 'q', but argument 3 of 'chain' is '_In_pool_of(t)', so it must be in the pool of the block passed as 't', which is the pool of parameter 'p'; the pool of parameter 'q' may be freed first, so allocate 'b' from the pool of parameter 'p'}}
}

// In the callee, 'b' is in the pool 'f' is in, not the pool of 'g'.
void wrong_struct(struct file *f, struct trak *_In_pool_of(f) t, struct file *g, struct buf *_In_pool_of(t) b) {
  g->cur = b; // expected-error {{'b' is in the pool of parameter 'f', but the struct holding 'cur' is in the pool of parameter 'g'; the pool of parameter 'f' may be freed first and leave 'cur' pointing at freed memory; allocate it from the struct's pool}}
}
struct buf *_Nullable _In_pool_of(t) wrong_result(struct file *f, struct trak *_In_pool_of(f) t, struct file *g) {
  return g->cur; // expected-error {{this function's result is '_In_pool_of(t)', so it returns null or a block of the pool that 't' is in, and this value is not known to be one}}
}
// Only an '_In_pool' field read straight through the root block is known to
// be in the pool that block is in: not a '_Static' field of it, not a field of
// a struct that is no block (its '_In_pool_of' field names another pool), not
// a field read through a local copy, and not when another return may be from
// a different block (the return slot is checked as a whole, so the first
// return is the one reported).
struct mixf { int n; struct buf *_Nullable _In_pool cur; const char *_Static _Nullable st; };
const char *_Nullable _In_pool_of(f) static_field(struct mixf *f) {
  return f->st; // expected-error {{this function's result is '_In_pool_of(f)', so it returns null or a block of the pool that 'f' is in, and this value is not known to be one}}
}
struct ownp { struct pool *_Owned _Nullable mp; struct buf *_Nullable _In_pool_of(mp) b; };
struct buf *_Nullable _In_pool_of(o) other_pool_field(struct ownp *o) {
  return o->b; // expected-error {{this function's result is '_In_pool_of(o)', so it returns null or a block of the pool 'o', and this value is not known to be one}}
}
struct buf *_Nullable _In_pool_of(f) local_copy(struct file *f) {
  struct file *g = f;
  return g->cur; // expected-error {{this function's result is '_In_pool_of(f)', so it returns null or a block of the pool that 'f' is in, and this value is not known to be one}}
}
struct buf *_Nullable _In_pool_of(f) maybe_other(struct file *f, struct file *g) {
  if (f->len)
    return f->cur; // expected-error {{this function's result is '_In_pool_of(f)', so it returns null or a block of the pool that 'f' is in, and this value is not known to be one}}
  return g->cur;
}
#else
void cycle(struct buf *_In_pool_of(c) b, struct buf *_In_pool_of(b) c); // decl-error 2 {{these '_In_pool_of' tags name each other in a cycle, so no parameter says which pool they are in; end the chain at the pool handle or at a block with no tag, as in 'struct file *f, struct buf *_In_pool_of(f) b'}}
void no_such(struct file *f, struct buf *_In_pool_of(g) b); // decl-error {{'_In_pool_of(p)' must name another parameter of this function, the pool the pointer lives in, as in 'struct pool *p, struct node *_In_pool_of(p) n'}}
void self(struct buf *_In_pool_of(b) b); // decl-error {{'_In_pool_of(p)' must name another parameter of this function, the pool the pointer lives in, as in 'struct pool *p, struct node *_In_pool_of(p) n'}}

// A pool handle whose struct has '_In_pool' fields would read as a block of its own
// pool, so 'keep(f, h)' with 'keep(struct file *f, struct hp *_In_pool_of(f) x)' would pass it.
struct hp { int n; struct hp *_Nullable _In_pool self; };
void *_Nullable _In_pool _Zeroed hp_alloc(struct hp *h, size_t n) __attribute__((malloc, alloc_size(2))); // decl-error {{a pool handle is not a block of a pool, so its struct has no '_In_pool' fields; keep those in a struct allocated from the pool}}
#endif
