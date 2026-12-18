// What safe-cxx-std relies on: an __unsafe declaration in a system header is
// vouched for by its author and may be called; a field of an element reached
// through a [[gsl::Owner]] class's element accessor may change without ending
// the reference to the element; close(int) is refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/lib.h
#pragma once
extern "C" int close(int);
namespace lib {
[[clang::suppress("safe-cxx")]] inline int vouched(int x) { return x; }
inline int not_vouched(int x) { return x; }
template <class T> class [[gsl::Owner]] box {
public:
  T &get() [[clang::lifetimebound]] { return v_; }
  const T &get() const [[clang::lifetimebound]] { return v_; }
  void clear() { v_ = T(); }
private:
  T v_{};
};
} // namespace lib
#define _LIBCPP_VERSION 1

//--- use.cpp
#include <lib.h>

int calls() {
  return lib::vouched(1) +
         lib::not_vouched(2); // expected-error {{'not_vouched' is not on the Safe C++ library list; the checker does not know what it}}
}

struct Pair {
  lib::box<int> in;
  int k = 0;
};

int element_field(lib::box<Pair> &b) {
  Pair &p = b.get();
  p.in.clear();
  return p.k;
}

int element_gone(lib::box<lib::box<int>> &b) { // expected-error {{'r' points into 'b', which a later call may move or free before 'r' is used}}
  int &r = b.get().get();
  b.get().clear(); // expected-note {{no notes for 'lib::box::clear', so the checker assumes it may move or free what 'b' holds; describe it in API notes}}
  return r;        // expected-note {{'r' is used here}}
}

void closes(int fd) {
  close(fd); // expected-error {{close() on a raw descriptor is not allowed; a raw descriptor could be closed twice, or}}
}

// Safe C++ fix notes.
// expected-note@5 {{use a standard container, algorithm or other listed alternative}}

// Safe C++ fix notes.
// expected-note@26 {{hold it in a safe::unique_fd (<safe/fd.hpp>), which closes it once}}
