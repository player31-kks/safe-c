// The library iterator types Safe C++ allows are named one by one: a std
// type is not allowed just because its name contains "iter".
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/lib.h
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
struct sneaky_iterator_like_thing {
  int n;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <lib.h>

// The other errors come from the name too: a std type named ...iter... is
// taken to be an iterator, so a borrow.
int sneaky() {
  std::sneaky_iterator_like_thing t; // expected-error {{'std::sneaky_iterator_like_thing' is not on the Safe C++ library list; the checker does}} \
                                     // expected-error {{'sneaky_iterator_like_thing' is not on the Safe C++ library list}} \
                                     // expected-error {{'t' holds a borrow inside a class}} \
                                     // expected-error {{a temporary of a class that holds a borrow}}
  return t.n;
}

// Safe C++ fix notes.
// expected-note@6 {{use a standard container, algorithm or other listed alternative}}
// expected-note@6 {{keep the reference, view or iterator in a variable of its own}}
// expected-note@6 {{use a standard container, algorithm or other listed alternative}}
// expected-note@6 {{use your own class with [[clang::lifetime_params(a)]]}}
