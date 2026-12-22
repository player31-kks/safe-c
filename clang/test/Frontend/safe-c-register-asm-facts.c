// What the other checks knew about a variable is gone once inline assembly sets
// it, its inputs must be initialized, and owners around it are still followed.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -target arm64-apple-macos14 -fsafe-c -fsyntax-only -Xclang -verify %t/ok.c
// RUN: %clang -target arm64-apple-macos14 -fsafe-c -fsyntax-only -Xclang -verify %t/bad.c
// RUN: %clang -target arm64-apple-macos14 -fsafe-c -fsyntax-only -Xclang -verify %t/owner.c

//--- ok.c
// expected-no-diagnostics
#include <safec.h>
#include <stdlib.h>
int owner(void) {
  int *__single _Owned _Nullable p = malloc(sizeof *p);
  if (!p)
    return 0;
  *p = 7;
  int v = *p, r;
  __asm__("add %w0, %w1, #1" : "=r"(r) : "r"(v));
  free(p);
  return r;
}

//--- bad.c
// expected-note@* {{errors above stopped the ownership check}}
#include <safec.h>
#define SET(v) __asm__("mov %w0, #100" : "=r"(v))
int after_test(int *__counted_by(4) p, unsigned i) __bounds_proven {
  if (i >= 4)
    return 0;
  SET(i);
  return p[i]; // expected-error {{cannot prove 'i < 4'}} expected-note {{check it first}}
}
int in_loop(int *__counted_by(4) p) __bounds_proven {
  int s = 0;
  for (unsigned i = 0; i < 4; i++) {
    SET(i);
    s += p[i]; // expected-error {{cannot prove 'i < 4'}} expected-note {{check it first}}
  }
  return s;
}
int from_init(int *__counted_by(4) p) __bounds_proven {
  unsigned i = 1;
  SET(i);
  return p[i]; // expected-error {{cannot prove 'i < 4'}} expected-note {{check it first}}
}
int length(int *__counted_by(n) p, int n) {
  SET(n); // expected-error {{external count of a pointer cannot be used with inline assembly}}
  return n > 0 ? p[0] : 0;
}
int unset(int x) {
  int a, r; // expected-note {{initialize the variable 'a'}}
  if (x) // expected-error {{variable 'a' is used uninitialized whenever 'if' condition is false}} expected-note {{remove the 'if'}}
    a = 1;
  __asm__("add %w0, %w1, #1" : "=r"(r) : "r"(a)); // expected-note {{uninitialized use occurs here}}
  return r;
}

//--- owner.c
#include <safec.h>
#include <stdlib.h>
int leak(void) {
  int *__single _Owned _Nullable p = malloc(sizeof *p);
  int r;
  __asm__("mov %w0, #1" : "=r"(r));
  return r; // expected-error {{}}
}
