// A borrow out of a library's struct ends when the struct is passed to a call
// that may change it, as one out of the program's own struct does. Before, a
// struct a system header defines counted as holding none of the program's
// owners, so such a call ended nothing: a session borrowed from a connection
// was accepted after the call that closed the connection (nginx mail).
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -isystem %t/sys -I %t/types -fsyntax-only -ferror-limit=0 -Xclang -verify -Xclang -verify-ignore-unexpected=note %t/a.c

//--- sys/conn.h
struct pool;
struct conn { void *data; struct pool *pool; int fd; };
struct rconn { void *data; struct pool *pool; int fd; };
struct lock { long sig; char opaque[56]; };

//--- types/conn.h
#include_next <conn.h>
#pragma clang safe_c types
struct rconn { void *_Unchecked _Nullable data; struct pool *_Owned _Nullable pool; int fd; };

//--- a.c
#include <conn.h>
typedef struct { int quit; } sess_t;
struct myconn { void *_Unchecked _Nullable data; int fd; };
void close_mine(struct myconn *c);
void close_conn(struct conn *c);
void peek_conn(const struct conn *c);
void close_rconn(struct rconn *c);
void peek_rconn(const struct rconn *c);
void peek_mine(const struct myconn *c);

__unsafe sess_t *sess(const struct conn *c) { return c->data; }
__unsafe sess_t *rsess(const struct rconn *c) { return c->data; }
__unsafe sess_t *msess(const struct myconn *c) { return c->data; }

// A struct a system header defines.
void sys_closed(struct conn *c) {
  sess_t *s = sess(c);
  close_conn(c);
  s->quit = 1; // expected-error {{'s' is used after the call to 'close_conn'}}
}
void sys_peeked(struct conn *c) {
  sess_t *s = sess(c);
  peek_conn(c);
  s->quit = 1;
}
void sys_again(struct conn *c) {
  close_conn(c);
  sess_t *s = sess(c);
  s->quit = 1;
}

// One a types file restates.
void restated_closed(struct rconn *c) {
  sess_t *s = rsess(c);
  close_rconn(c);
  s->quit = 1; // expected-error {{'s' is used after the call to 'close_rconn'}}
}
void restated_peeked(struct rconn *c) {
  sess_t *s = rsess(c);
  peek_rconn(c);
  s->quit = 1;
}

// The program's own: the same verdicts.
void mine_closed(struct myconn *c) {
  sess_t *s = msess(c);
  close_mine(c);
  s->quit = 1; // expected-error {{'s' is used after the call to 'close_mine'}}
}
void mine_peeked(struct myconn *c) {
  sess_t *s = msess(c);
  peek_mine(c);
  s->quit = 1;
}

// A library struct with no pointer in it holds nothing to free: a global
// holding one may still be passed to be changed.
struct mutex { struct lock l; };
_Thread_local struct mutex big_lock;
void lock_it(struct mutex *m);
void lock_global(void) { lock_it(&big_lock); }
