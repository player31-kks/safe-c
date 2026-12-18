// H4 also lets a struct with '_In_pool' fields hold '_Static' pointers (config
// or literal memory, which no pool ends) and structs of numbers at any depth,
// as nginx's mp4 module keeps its atom headers and the location's config next
// to its pool buffers. A value read from a '_Static' field outlives the pool.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -verify %s
// expected-no-diagnostics
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _Static [[clang::annotate_type("safec_static")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _In_pool_of(p) [[clang::annotate_type("safec_in_pool_of", #p)]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#define NULL ((void *)0)
typedef unsigned long size_t;
typedef unsigned char u_char;
struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
struct pool *_Owned _Nullable pool_create(void);
void pool_destroy(struct pool *_Owned p);
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

typedef struct { size_t buffer_size; int start_key_frame; } conf_t;
static const conf_t default_conf = {4096, 1};

typedef struct { u_char chunk[4]; u_char samples[4]; u_char id[4]; } stsc_entry_t;
typedef struct {
  u_char size[4];
  u_char name[4];
  struct { u_char media_time[8]; u_char rate[4]; } entry;
  long long durations[2];
  double scale;
  enum { AUDIO, VIDEO } kind;
  unsigned flags : 3;
} elst_atom_t;

struct trak {
  struct trak *_Nullable _In_pool next;
  u_char *_Nullable _In_pool buffer;
  const conf_t *_Static _Nullable conf;
  const char *_Static _Nullable name;
  stsc_entry_t start, ends[2];
  elst_atom_t elst;
};

static void fill(struct pool *p, struct trak *_In_pool_of(p) t, const conf_t *_Static conf) {
  t->conf = conf;
  t->name = "mp4";
  t->start.chunk[0] = 1;
  t->ends[1].id[3] = 2;
  t->elst.entry.rate[1] = 3;
  t->elst.durations[0] = 4;
  t->buffer = pool_alloc(p, 16);
}

// The config pointer read out of a block is still good once the pool is gone.
size_t outlive(void) {
  struct pool *_Owned _Nullable p = pool_create();
  if (!p)
    return 0;
  struct trak *_Nullable t = pool_alloc(p, sizeof *t);
  const conf_t *_Static _Nullable c = NULL;
  if (t) {
    fill(p, t, &default_conf);
    t->conf = &default_conf;
    c = t->conf;
  }
  pool_destroy(p);
  return c ? c->buffer_size : 0;
}

// Null is any '_Static' pointer.
void clear(struct pool *p, struct trak *_In_pool_of(p) t) {
  t->conf = NULL;
  t->name = NULL;
}
