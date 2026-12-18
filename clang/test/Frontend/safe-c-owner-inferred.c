// A local pointer with no ownership annotation, initialized from a call that
// returns an owner, is that owner as if '_Owned' were written (issue #1): the
// same checks follow. Only a fresh owner counts; from another variable, a mixed
// '?:' or a later assignment it stays a borrow and must be written.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -isystem %t/sys -I %t/types -fsyntax-only -ferror-limit=0 -Xclang -verify %t/ok.c
// RUN: %clang -fsafe-c -isystem %t/sys -I %t/types -fsyntax-only -ferror-limit=0 -Xclang -verify %t/bad.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/mixed.c

//--- sys/widget.h
struct widget { int n; };
struct widget *widget_new(void);
void widget_free(struct widget *w);

//--- types/widget.h
#include_next <widget.h>
#pragma clang safe_c types
void widget_free(struct widget *_Owned _Nullable w);
struct widget *_Owned _Nullable widget_new(void)
    __attribute__((malloc(widget_free, 1)));

//--- ok.c
// expected-no-diagnostics
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <widget.h>

struct holder { char *_Owned _Nullable buf; };

char *_Owned _Nullable make(void) { return malloc(4); }

void use(char *p) { if (p) p[0] = 1; }

int fresh(void) {
  char *c = malloc(6);
  if (!c)
    return 1;
  use(c); // lent, then freed: the issue's third case
  c[0] = 'c';
  free(c);
  return 0;
}

int cast_and_zeroed(void) {
  int *a = (int *)calloc(4, sizeof(int));
  char *m = make();
  free(a);
  free(m);
  return 0;
}

int string(const char *s) {
  char *d = strdup(s);
  int r = d ? (int)strlen(d) : 0;
  free(d);
  return r;
}

int file(void) {
  FILE *f = fopen("/dev/null", "r");
  if (!f)
    return 1;
  fclose(f);
  return 0;
}

int library(void) {
  struct widget *w = widget_new(); // from the types file's contract
  if (!w)
    return 1;
  w->n = 1;
  widget_free(w);
  return 0;
}

void drop(struct holder *h) {
  char *b = _Take(h->buf);
  free(b);
}

//--- bad.c
#include <stdlib.h>
#include <widget.h>

void leak(void) {
  char *c = malloc(6); // expected-error@+1 {{'c' still owns memory when the function returns; free it first, or give it away ('c' is an owner because its initializer returns one)}}
}

void twice(void) {
  char *c = malloc(6);
  free(c);
  free(c); // expected-error {{}} expected-note@-1 {{'c' is freed here}}
}

void wrong_free(void) {
  struct widget *w = widget_new();
  free(w); // expected-error {{made by 'widget_new', so 'widget_free' must free it}}
}

void frees_borrow(char *p) {
  free(p); // expected-error {{freed: this is a borrow}}
}

// Not inferred: from a variable, a later assignment, or a mixed '?:'.
void from_variable(void) {
  char *_Owned c = malloc(6);
  char *d = c;
  free(d); // expected-error {{freed: this is a borrow}}
  free(c);
}

void assigned_later(void) {
  char *p;
  p = malloc(6); // expected-error {{the result is an owner; keep it in an '_Owned' variable}}
}

//--- mixed.c
// (Its own file: this is a Sema error, which stops the ownership checks.)
#include <stdlib.h>
void mixed(int k) {
  char buf[4];
  char *p = k ? malloc(4) : buf; // expected-error {{can treat memory as the wrong type}} expected-note {{}}
  (void)p;
}
// expected-note@* {{above stopped the ownership check}}
