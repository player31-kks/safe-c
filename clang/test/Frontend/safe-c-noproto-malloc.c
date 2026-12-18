// Two rules the ownership checker read differently from the rest of Safe C
// (found porting NIST Juliet, 2026-11-30):
//  - a function written 'void f() { }' (C17, no prototype) is called through a
//    cast of its address; that call is a call by name, not a conversion.
//  - malloc returns zeroed memory under Safe C (code generation calls calloc),
//    so a struct that holds owners may be allocated with it.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/ok.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/bad.c

//--- ok.c
// expected-no-diagnostics
#include <stdlib.h>
static void tick() { }
static int answer() { return 42; }
struct node { int *_Owned _Nullable item; };
int main(void) {
  tick();
  int a = answer();
  struct node *_Owned _Nullable n = malloc(sizeof(struct node));
  if (!n)
    return 1;
  free(_Take(n->item)); // null: malloc zeroed it
  free(n);
  return a - 42;
}

//--- bad.c
static int answer() { return 42; }
int main(void) {
  return answer(1); // expected-error {{passing arguments to 'answer' without a prototype}} expected-warning {{too many arguments in call to 'answer'}}
}
// expected-note@* {{above stopped the ownership check}}
