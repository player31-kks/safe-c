// A function with a library function's name and more parameters than it: the
// ownership check compared it with the compiler's own declaration, and read a
// parameter that one does not have.
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s

struct pool;
struct node { int v; struct node *_In_pool _Nullable next; };

int strlen(int a, int b, int c) { return a + b + c; } // expected-warning {{incompatible redeclaration of library function 'strlen'}} expected-note {{'strlen' is a builtin}}

int index(const int *__counted_by(n) p, int n, int i) { return p[i]; } // expected-warning {{incompatible redeclaration of library function 'index'}} expected-note {{'index' is a builtin}}

// A tag on the parameter the other declaration lacks is still a disagreement.
int abs(int a, struct pool *p, struct node *_In_pool_of(p) n); // expected-warning {{incompatible redeclaration of library function 'abs'}} expected-note {{'abs' is a builtin}} expected-error {{this declaration of 'abs' disagrees with an earlier one about '_In_pool_of'}}
