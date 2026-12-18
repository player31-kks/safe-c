// A callback's 'void *user' (issue 8): an API declared
// '__attribute__((callback(cb, user)))' hands 'user' to 'cb'. A 'static'
// callback whose every use pairs it with a 'T *' turns its 'void *' back into
// that 'T *' without '__unsafe', and the call may change what '*user' owns.
// Each refused case is its own file: the ownership checker runs only on files
// without type errors.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/ok.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/not-static.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/escapes.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/other-type.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/other-use.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/two-types.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/used-after.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/later.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/promise.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/shape.c

//--- api.h
#include <stdlib.h>
typedef int (*handler)(void *user, const char *name);
// inih's ini_parse: calls 'h' only before it returns.
int parse(const char *s, handler h _Noescape, void *user)
    __attribute__((callback(h, user, __)));
// Keeps 'h' and may call it after it returns.
int later(handler h, void *user) __attribute__((callback(h, user, __)));
struct cfg { int v; int *_Owned _Nullable p; };
struct other { int w; };

//--- ok.c
// expected-no-diagnostics
#include "api.h"
static int on_value(void *user, const char *name) {
  struct cfg *c = (struct cfg *)user;
  free(_Take(c->p));
  c->v++;
  (void)name;
  return 1;
}
// A definition keeps the attribute's promise: 'user' goes only to 'h'.
int run(handler h _Noescape, void *user) __attribute__((callback(h, user, __))) {
  return h(user, "x") + parse("y", h, user);
}
static int on_plain(void *user, const char *name) {
  struct other *o = (struct other *)user;
  o->w++;
  (void)name;
  return 1;
}
// A bounds check around the call visits its arguments before the call.
void sort_with(void *__sized_by(n * w) base, size_t n, size_t w, void *thunk,
               int (*compar)(void *, const void *, const void *) _Noescape)
    __attribute__((callback(compar, thunk, __, __)));
struct order { int desc; };
static int by_order(void *thunk, const void *a, const void *b) {
  struct order *o = (struct order *)thunk;
  (void)a; (void)b;
  return o->desc;
}
void sort3(int *__counted_by(3) v) {
  struct order o = {1};
  sort_with(v, 3, sizeof v[0], &o, by_order);
}
int main(void) {
  struct cfg c = {0, 0};
  c.p = calloc(1, sizeof(int));
  int r = parse("x", on_value, &c) + run(on_value, &c);
  free(_Take(c.p));
  return r;
}

//--- not-static.c
#include "api.h"
int on_value(void *user, const char *name) { // expected-note {{make 'on_value' 'static'}}
  struct cfg *c = (struct cfg *)user; // expected-error {{converting 'void *__single' to 'struct cfg *' can treat memory as the wrong type}} \
                                      // expected-note {{keep the typed pointer}}
  (void)name;
  return c->v;
}
int use(void) {
  struct cfg c = {0, 0};
  return parse("x", on_value, &c); // expected-error {{'struct cfg' holds pointers, and passing it as 'void *' lets 'parse' write any bytes into it}}
}
// expected-note@* {{above stopped the ownership check}}

//--- escapes.c
#include "api.h"
static int on_value(void *user, const char *name) {
  struct other *o = (struct other *)user; // expected-error {{can treat memory as the wrong type}} expected-note {{keep the typed pointer}}
  (void)name;
  return o->w;
}
int use(void) {
  struct other o = {0};
  return parse("x", on_value, &o);
}
handler keep(void) {
  return on_value; // expected-note {{the address of 'on_value' is used here other than as the callback of a call declared 'callback(...)', so it could be called with any pointer}}
}
// expected-note@* {{above stopped the ownership check}}

//--- other-type.c
#include "api.h"
static int on_value(void *user, const char *name) {
  struct cfg *c = (struct cfg *)user; // expected-error {{can treat memory as the wrong type}} expected-note {{keep the typed pointer}}
  (void)name;
  return c->v;
}
int f(void) {
  struct other o = {0};
  return parse("x", on_value, &o); // expected-note {{here 'on_value' is handed 'struct other *__bidi_indexable', not 'struct cfg *'}}
}
// expected-note@* {{above stopped the ownership check}}

//--- other-use.c
#include "api.h"
void sink(void *p);
static int on_value(void *user, const char *name) {
  struct other *o = (struct other *)user; // expected-error {{can treat memory as the wrong type}} expected-note {{keep the typed pointer}}
  sink(user); // expected-note {{'on_value' uses its 'void *' parameter here for something other than turning it into 'struct other *'}}
  (void)name;
  return o->w;
}
int use(void) {
  struct other o = {0};
  return parse("x", on_value, &o);
}
// expected-note@* {{above stopped the ownership check}}

//--- two-types.c
#include "api.h"
static int on_value(void *user, const char *name) {
  struct other *o = (struct other *)user; // expected-error {{can treat memory as the wrong type}} expected-note {{keep the typed pointer}}
  const struct other *k = (const struct other *)user; // expected-error {{can treat memory as the wrong type}} expected-note {{keep the typed pointer}} \
                                                      // expected-note 2 {{'on_value' also turns it into 'const struct other *' here}}
  (void)name;
  return o->w + k->w;
}
int use(void) {
  struct other o = {0};
  return parse("x", on_value, &o);
}
// expected-note@* {{above stopped the ownership check}}

//--- used-after.c
#include "api.h"
static int on_value(void *user, const char *name) {
  struct cfg *c = (struct cfg *)user;
  free(_Take(c->p));
  (void)name;
  return 1;
}
int f(struct cfg *c) {
  int *_Nullable q = c->p; // expected-note {{'q' points into what 'c' owns from here}}
  if (!q) return 0;
  parse("x", on_value, c); // expected-note {{'on_value', which 'parse' calls back, may change what 'c' owns, which can move or free what 'q' points to}}
  return *q; // expected-error {{'q' is read after the call to 'parse' on line 11}} expected-note {{get 'q' again from 'c' after the call}}
}

//--- later.c
#include "api.h"
static int on_value(void *user, const char *name) {
  struct cfg *c = (struct cfg *)user;
  (void)name;
  return c->v;
}
int f(void) {
  struct cfg c = {0, 0};
  return later(on_value, &c); // expected-error {{'later' may call its callback after it returns, when what its 'void *' points to may be gone; pass a global that is not '_Thread_local', or declare the callback parameter '_Noescape' if 'later' calls it only before returning}}
}

//--- promise.c
#include "api.h"
int run(handler h _Noescape, void *user) __attribute__((callback(h, user, __))) {
  struct other o = {0};
  return h(&o, "x"); // expected-error {{'run' is declared to call 'h' with 'user', so 'user' is only passed to 'h', and 'h' is only called with 'user' or passed on with it to another function declared 'callback(...)'; or mark 'run' '__unsafe'}}
}
// '_Noescape' promises 'h' is not kept, so it does not go on to 'later'.
int run2(handler h _Noescape, void *user) __attribute__((callback(h, user, __))) {
  return later(h, user); // expected-error {{'run2' is declared to call 'h' with 'user'}}
}
// expected-note@* {{above stopped the ownership check}}

//--- shape.c
#include "api.h"
int none(handler h, void *user) __attribute__((callback(h, __, __))); // expected-error {{name exactly one 'void *' parameter}}
int text(handler h, const char *s) __attribute__((callback(h, __, s))); // expected-error {{name exactly one 'void *' parameter}}
int maybe(handler h, void *_Nullable user) __attribute__((callback(h, user, __))); // expected-error {{name exactly one 'void *' parameter}}
// expected-note@* {{above stopped the ownership check}}
