// Round 7 (2026-11-30): '(p + k)->f' had no range check; 'alloc_size' added
// after the definition, or forwarded through a narrowing conversion, promised
// more than the body allocated; an '__int128' constant index crashed Sema.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/sema.c
// RUN: %clang -fsafe-c -O1 -S -emit-llvm -o - %t/arrow.c | FileCheck %s
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/before.c
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %t/knr.c

//--- sema.c
#include <stdlib.h>
[[gnu::alloc_size(1)]] void *_Owned _Nullable one(size_t a, size_t b) { return malloc(a); }
[[gnu::alloc_size(1, 2)]] void *_Owned _Nullable one(size_t a, size_t b); // expected-error {{'one' is already defined, and its body was checked against the 'alloc_size' written there}} expected-error {{an earlier declaration of 'one' gives 'alloc_size' different sizes}}
[[gnu::alloc_size(1)]] void *_Owned _Nullable small(unsigned char n) { return malloc(n); }
[[gnu::alloc_size(1)]] void *_Owned _Nullable narrows(size_t n) { return small(n); } // expected-error {{'narrows' is marked 'alloc_size'}}
[[gnu::alloc_size(1)]] void *_Owned _Nullable widens(unsigned char n) { return malloc(n); }
int wide(char *__counted_by(n) p, size_t n) {
  return p[((unsigned __int128)1 << 64) + 4]; // no crash: checked at run time
}
// expected-note@* {{above stopped the ownership check}}

//--- arrow.c
struct T { int x, y; };
// CHECK-LABEL: define {{.*}}@f(
// CHECK: safec.panic
void f(struct T *__counted_by(n) p, int n, int k) { (p + k)->y = 3; }

//--- before.c
// Round 8: a declaration before the definition with a different alloc_size.
#include <stdlib.h>
[[gnu::alloc_size(2)]] void *_Owned _Nullable my(size_t a, size_t b);
[[gnu::alloc_size(1)]] void *_Owned _Nullable my(size_t a, size_t b) { return malloc(a); } // expected-error {{an earlier declaration of 'my' gives 'alloc_size' different sizes}}
[[gnu::alloc_size(1)]] void *_Owned _Nullable same(size_t a);
[[gnu::alloc_size(1)]] void *_Owned _Nullable same(size_t a) { return malloc(a); }
// expected-note@* {{above stopped the ownership check}}

//--- knr.c
// Round 9: a K&R alloc_size definition crashed the call's bounds handling.
#include <stdlib.h>
[[gnu::alloc_size(1)]] char *_Owned _Nullable f(n) unsigned char n; { return malloc(n); } // expected-error {{a function definition without a prototype is deprecated}}
int main(void) { char *_Owned _Nullable p = f(3); free(p); return 0; }
// expected-note@* {{above stopped the ownership check}}
