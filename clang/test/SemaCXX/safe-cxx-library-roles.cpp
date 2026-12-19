// Safe C++ reads a library call by the standard's signature, not by one
// library's parameter or class names: a library spelled unlike libc++ gets
// the same errors.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs -verify %s

#include <safe-cxx-mock-library.h>

void f(std::vector<int> &v, std::vector<int> &w) {
  // expected-error@+3 {{'w.begin()' overlaps another argument the callee takes as a mutable borrow; a write through it could change}}
  // expected-error@+2 {{an algorithm writing through a plain output iterator}}
  // expected-error@+1 {{an iterator range that is not X.begin(), X.end() is not allowed; nothing checks that the}}
  std::copy(v.begin(), w.end(), w.begin());
  std::copy(v.begin(), v.end(), w.begin()); // expected-error {{an algorithm writing through a plain output iterator is not allowed; nothing stops it at}}
  // expected-error@+1 {{this range's two iterators may come from different containers; a loop from one to the}}
  std::equal(v.begin(), v.end(), w.begin()); // expected-error {{an algorithm that reads a second range given only by its start is not allowed; nothing}}
  auto it = v.begin();
  std::ranges::advance(it, w.begin()); // expected-error {{'it' is passed to be changed, and it holds a reference, view or iterator; the callee}}
}

// Safe C++ fix notes.
// expected-note@12 {{pass the object once}}
// expected-note@12 {{or copy what the call needs into a local first}}
// expected-note@15 {{take both ends from the same container: v.begin(), v.end()}}
// expected-note@17 {{assign the new value where it is declared}}

// Safe C++ fix notes.
// expected-note@12 {{pass the whole container}}
// expected-note@12 {{or std::span(v).subspan(i, n), to a std::ranges algorithm}}
// expected-note@12 {{write to std::back_inserter(out)}}
// expected-note@12 {{or use the container's assign}}
// expected-note@13 {{write to std::back_inserter(out)}}
// expected-note@13 {{or use the container's assign}}
// expected-note@15 {{use the std::ranges form, which takes both whole ranges}}
