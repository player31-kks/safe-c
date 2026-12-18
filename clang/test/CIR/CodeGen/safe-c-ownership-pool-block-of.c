// '_In_pool_of(f)' where 'f' is a block, not the pool handle: a block of the
// pool 'f' is in. Helpers take a block and others from its pool with no pool
// handle, and tags chain ('_In_pool_of(t)' with 't' itself '_In_pool_of(f)').
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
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

// The file and a buffer from its pool.
static void set_cur(struct file *f, struct buf *_In_pool_of(f) b) { f->cur = b; b->next = f->cur; }
// The update_* helpers: the file and a trak, both blocks of one pool.
static void update(struct file *f, struct trak *_In_pool_of(f) t) { t->out = f->cur; f->trak = t; }
// A chain: 'b' is in the pool 't' is in, which is the pool 'f' is in.
static void chain(struct trak *_In_pool_of(f) t, struct file *f, struct buf *_In_pool_of(t) b) { t->out = b; f->cur = b; b->next = t->out; }
// A result in the pool of a block.
static struct buf *_Nullable _In_pool_of(t) out_of(struct file *f, struct trak *_In_pool_of(f) t) { return t->out; }
// An '_In_pool' field of the root block is in the pool that block is in (H2),
// also through more such fields and when another parameter is tagged to it.
static struct buf *_Nullable _In_pool_of(f) cur_of(struct file *f) { return f->cur; }
static struct buf *_Nullable _In_pool_of(f) cur_of2(struct file *f, struct trak *_In_pool_of(f) t) { return f->cur; }
static struct buf *_Nullable _In_pool_of(t) cur_of3(struct file *f, struct trak *_In_pool_of(f) t) { return f->cur; }
static struct buf *_Nullable _In_pool_of(f) next_of(struct file *f) {
  if (!f->cur)
    return NULL;
  return f->cur->next;
}
static struct buf *_Nullable _In_pool_of(f) trak_out(struct file *f) {
  if (f->trak)
    return f->trak->out;
  return NULL;
}
// A caller with no pool handle passes its blocks on.
static void relay(struct file *f, struct trak *_In_pool_of(f) t, struct buf *_In_pool_of(t) b) {
  set_cur(f, b);
  update(f, t);
  chain(t, f, b);
  struct buf *_Nullable o = out_of(f, t);
  if (o)
    set_cur(f, o);
}
// An '_In_pool' field of a block is in its pool.
static void from_field(struct file *f) {
  if (f->cur)
    set_cur(f, f->cur);
  if (f->trak && f->trak->out)
    chain(f->trak, f, f->trak->out);
}
// A block of a pool handle passed as the block.
static void mixed(struct pool *p, struct file *_In_pool_of(p) f) {
  struct buf *_Nullable b = pool_alloc(p, sizeof *b);
  if (b)
    set_cur(f, b);
}
int use(void) {
  struct pool *_Nullable p = pool_create();
  if (!p)
    return 0;
  struct file *_Nullable f = pool_alloc(p, sizeof *f);
  struct trak *_Nullable t = pool_alloc(p, sizeof *t);
  struct buf *_Nullable b = pool_alloc(p, sizeof *b);
  if (f && t && b) {
    set_cur(f, b);
    update(f, t);
    chain(t, f, b);
    relay(f, t, b);
    from_field(f);
    mixed(p, f);
    struct buf *_Nullable o = out_of(f, t);
    if (o)
      o->n = 1;
    struct buf *_Nullable c = cur_of(f);
    if (c)
      set_cur(f, c);
    if ((c = cur_of2(f, t)) || (c = cur_of3(f, t)) || (c = next_of(f)) || (c = trak_out(f)))
      c->n = 2;
  }
  pool_destroy(p);
  return 0;
}
