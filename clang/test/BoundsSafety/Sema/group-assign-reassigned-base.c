// RUN: %clang_cc1 -fsyntax-only -fbounds-safety -verify %s

// Assignments are grouped by the spelling of their base, so 'b = y;' between
// two 'b->pos = ...; b->last = ...;' pairs used to merge both pairs into one
// group. Assigning the base ends the group; each pair is checked on its own.

#include <ptrcheck.h>

typedef struct {
  unsigned char *__ended_by(last) pos;
  unsigned char *last;
} buf_t;

typedef struct {
  int *__counted_by(n) p;
  int n;
} vec_t;

void two_pairs(buf_t *x, buf_t *y, unsigned char *__counted_by(4) s,
               unsigned char *__counted_by(4) t) {
  buf_t *b;
  b = x;
  b->pos = s;
  b->last = s + 4;
  b = y;
  b->pos = t;
  b->last = t + 4;
}

void two_counted(vec_t *x, vec_t *y, int *__counted_by(4) s) {
  vec_t *v = x;
  v->p = s;
  v->n = 4;
  v = y;
  v->p = s;
  v->n = 4;
}

void stepped_base(buf_t *__counted_by(2) bufs, unsigned char *__counted_by(4) s) {
  buf_t *b = bufs;
  b->pos = s;
  b->last = s + 4;
  b++;
  b->pos = s;
  b->last = s + 4;
}

void same_base_twice(buf_t *x, unsigned char *__counted_by(4) s) {
  buf_t *b = x;
  b->pos = s; // expected-note{{previously assigned here}}
  b->last = s + 4; // expected-note{{previously assigned here}}
  // expected-error@+1{{multiple consecutive assignments to a ranged pointer 'pos' must be simplified; keep only one of the assignments}}
  b->pos = s;
  // expected-error@+1{{multiple consecutive assignments to a ranged pointer 'last' must be simplified; keep only one of the assignments}}
  b->last = s + 4;
}

void split_counted(vec_t *x, vec_t *y, int *__counted_by(4) s) {
  vec_t *v = x;
  // expected-error@+1{{assignment to 'int *__single __counted_by(n)' (aka 'int *__single') 'v->p' requires corresponding assignment to 'v->n'; add self assignment 'v->n = v->n' if the value has not changed}}
  v->p = s;
  v = y;
  // expected-error@+1{{assignment to 'v->n' requires corresponding assignment to 'int *__single __counted_by(n)' (aka 'int *__single') 'v->p'; add self assignment 'v->p = v->p' if the value has not changed}}
  v->n = 4;
}

void split_ended(buf_t *x, buf_t *y, unsigned char *__counted_by(4) s) {
  buf_t *b = x;
  // expected-error@+1{{assignment to 'unsigned char *__single __ended_by(last)' (aka 'unsigned char *__single') 'b->pos' requires corresponding assignment to 'b->last'; add self assignment 'b->last = b->last' if the value has not changed}}
  b->pos = s;
  b = y;
  // expected-error@+1{{assignment to 'unsigned char *__single __ended_by(last)' (aka 'unsigned char *__single') 'b->last' requires corresponding assignment to 'b->pos'; add self assignment 'b->pos = b->pos' if the value has not changed}}
  b->last = s + 4;
}
