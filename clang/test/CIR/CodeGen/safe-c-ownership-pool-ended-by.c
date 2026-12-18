// A library pool struct restated in a types file with an '__ended_by'
// '_In_pool' range (nginx's ngx_buf_t): the restated end pointer's type is
// rebuilt without the mark, so the field, not its type, says it is '_In_pool'.
// Such a struct, and one embedding it, is a block a pool may hold.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -isystem %t/sys -I %t/types -verify %t/main.c

//--- sys/lib.h
typedef unsigned long size_t;
struct buf { unsigned char *pos; unsigned char *last; int n; };

//--- types/lib_types.h
#include <ptrcheck.h>
#include <lib.h>
#define _Owned [[clang::annotate_type("safec_owned")]]
#define _In_pool [[clang::annotate_type("safec_in_pool")]]
#define _Zeroed __attribute__((annotate("safec_zeroed")))
#pragma clang safe_c types
struct buf {
  unsigned char *__ended_by(last) _In_pool pos;
  unsigned char *_In_pool last;
  int n;
};

//--- main.c
#include "lib_types.h"

struct chunk { struct chunk *_Owned _Nullable next; };
struct pool { struct chunk *_Owned _Nullable chunks; };
void *_Nullable _In_pool _Zeroed pool_alloc(struct pool *p, size_t n) __attribute__((malloc, alloc_size(2)));

struct file { struct buf b; struct buf *_Nullable _In_pool cur; };

int ok(struct pool *p) {
  struct buf *_Nullable b = pool_alloc(p, sizeof(struct buf));
  struct file *_Nullable f = pool_alloc(p, sizeof(struct file));
  return (b ? b->n : 0) + (f ? f->b.n : 0);
}
// expected-no-diagnostics
