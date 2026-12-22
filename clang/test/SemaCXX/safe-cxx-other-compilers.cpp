// A file that uses Safe C++'s keywords builds with any compiler, without a
// warning, once it includes <safe/config.hpp>; safec++ still checks it. CI
// also compiles this file with g++ and a stock clang++.
// RUN: %clang_cc1 -std=c++17 -fsyntax-only -Wall -Wextra -Werror -isystem %S/../../../safe-cxx-std %s
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -Wall -Wextra -Werror -isystem %S/../../../safe-cxx-std %s
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/../../../safe-cxx-std %s
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -DBAD -verify -isystem %S/../../../safe-cxx-std %s
#include <safe/config.hpp>

__unsafe int low_byte(int x) { return x & 0xff; }

class __unsafe Counter {
  int n = 0;

public:
  __unsafe int next() { return ++n; }
};

__bounds_proven
int twice(int x) { return x * 2; }

__bounds_unproven
int thrice(int x) { return x * 3; }

#ifdef BAD
// The header must not turn the keywords off under -fsafe-cxx: the same body is
// accepted with __unsafe and refused without it.
__unsafe int vouched(const int *p) { return p[1]; }
int checked(const int *p) { return p[1]; } // expected-error {{indexes a C array or raw pointer}} expected-note {{use std::array}}
#endif
