// An '_Atomic _Bool' is loaded, stored and exchanged as a byte.
// REQUIRES: system-darwin
// RUN: %clang -fsafe-c -fsyntax-only -Xclang -verify %s
// expected-no-diagnostics
#include <stdatomic.h>
#include <stdbool.h>
static atomic_bool done;
static _Atomic _Bool flag = 1;
struct job { _Atomic _Bool ready; int n; };

bool builtins(void) {
  bool want = false;
  atomic_store(&done, true);
  bool old = atomic_exchange(&flag, false);
  return atomic_compare_exchange_strong(&flag, &want, true) && old && atomic_load(&done);
}
bool operators(struct job *j) {
  j->ready = 5;
  j->ready = !j->ready;
  flag = j->ready;
  return flag;
}
