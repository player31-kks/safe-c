// Safe C++'s bounds checks are libc++'s hardening. With another standard
// library, v[i] would compile unchecked, so a translation unit that includes
// one is refused.

// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -nostdinc++ -isystem %S/Inputs/safe-cxx-other-stdlib -verify=other %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -DNO_STD -verify=none %s

#ifndef NO_STD
#include <vector>
// other-error@Inputs/safe-cxx-other-stdlib/vector:* {{a standard library other than libc++ is not allowed; its bounds checks come from libc++'s hardening}}
int f(std::vector<int> &v) { return v[0]; } // unchecked with that library
#else
// A file with no standard headers needs no library.
// none-no-diagnostics
int g(int x) { return x + 1; }
#endif
