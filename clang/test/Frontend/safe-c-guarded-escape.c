// A pointer into guarded data, kept past the unlock, would let a write race.
// Any part of a guarded variable counts: an array element, a field, the
// array itself as a pointer (review 2026-11-29: '&table[1]' got past). Indexing
// it and passing it straight to a call under the lock stay allowed.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -iquote %S/../../../safe-c-std -fsyntax-only -Xclang -verify %s
#define THREAD_NAME workers
#define THREAD_JOB struct job
struct job { int n; };
#include "thread.h"
#include <string.h>
struct node { int v; int w[2]; };
struct mutex lock = MUTEX_INIT;
struct node table[4] _Guarded_by(lock);
struct node one _Guarded_by(lock);
void element(void) { mutex_lock(&lock); struct node *p = &table[1]; mutex_unlock(&lock); p->v = 2; } // expected-error {{table is guarded by a lock, and a pointer to it kept here could be used without the lock}}
void decay(void) { mutex_lock(&lock); struct node *p = table; mutex_unlock(&lock); p->v = 2; } // expected-error {{table is guarded by a lock}}
void field(void) { mutex_lock(&lock); int *p = &table[2].v; mutex_unlock(&lock); *p = 2; } // expected-error {{table is guarded by a lock}}
void inner(void) { mutex_lock(&lock); int *p = one.w; mutex_unlock(&lock); *p = 2; } // expected-error {{one is guarded by a lock}}
void moved(void) { mutex_lock(&lock); struct node *p = table + 1; mutex_unlock(&lock); p->v = 2; } // expected-error {{table is guarded by a lock}}
static void set(struct node *n) { n->v = 1; }
void ok(void) {
  struct node c[4];
  mutex_lock(&lock);
  table[1].v = 3;
  one.w[1] = 4;
  set(&table[0]);
  memcpy(c, table, sizeof c);
  mutex_unlock(&lock);
}
// expected-note@* {{above stopped the ownership check}}
