// The ownership, initialization and bounds checks see through an asm statement
// with no instructions: a pointer it is given must be live, and is not freed by
// it, and an integer it hands back must have been set.
// REQUIRES: system-darwin
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/ok.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/bad.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/uninit.c

//--- ok.c
// expected-no-diagnostics
#include <stdlib.h>
struct node { int v; };
void keep(void) {
  struct node *__single _Owned _Nullable p = malloc(sizeof *p);
  __asm__ volatile("" : : "r"(p) : "memory");
  free(p);
}
int pick(int *__counted_by(n) a, int n, int i) {
  __asm__("" : "+r"(i));
  return a[i];
}

//--- bad.c
#include <stdlib.h>
struct node { int v; };
void freed(void) {
  struct node *__single _Owned _Nullable p = malloc(sizeof *p);
  free(p); // expected-note {{'p' is freed here}}
  __asm__("" : : "r"(p)); // expected-error {{'p' is used after it was freed}}
}
void leaked(void) {
  struct node *__single _Owned _Nullable p = malloc(sizeof *p);
  __asm__("" : : "r"(p));
} // expected-error {{'p' still owns memory when the function returns}}

//--- uninit.c
// expected-note@*:* {{1 error above stopped the ownership check}}
int unset(void) {
  int x; // expected-note {{initialize the variable 'x'}}
  __asm__("" : "+r"(x)); // expected-error {{variable 'x' is uninitialized when used here}}
  return x;
}
