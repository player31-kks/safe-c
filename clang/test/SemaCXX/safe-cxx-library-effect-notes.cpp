// A library's API notes can say what each member does to the elements, as
// safecxx-std.apinotes does for std: get() only reads, so a borrow from it
// survives the next get(); grow() invalidates, so the borrow ends there.
// Without the method notes every non-const call ends it.
// API notes apply to the headers next to them, so each notes file gets its
// own copy of the library.
// RUN: rm -rf %t && split-file %s %t
// RUN: cp %t/sys/lib.h %t/notes/lib.h && cp %t/sys/lib.h %t/kind/lib.h
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/notes -verify=notes %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/kind -verify=nonotes %t/use.cpp
// Notes next to a header that is not a system header are ignored: that
// header is checked code, and its bodies are what the analysis trusts.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/sys -I %t/checked -verify=checked %t/own.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/spelled.cpp

//--- notes/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: bag
        SafeCXXKind: owner
        Methods:
          - Name: get
            SafeCXXEffect: reads
          - Name: grow
            SafeCXXEffect: invalidates

//--- kind/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: bag
        SafeCXXKind: owner

//--- sys/lib.h
#pragma once
namespace lib {
template <class T> class bag {
public:
  bag() {}
  bag(const bag &) = delete;
  ~bag() { delete[] p_; }
  T &get(unsigned i) { return p_[i]; }
  void grow() {
    T *q = new T[n_ + 1]();
    for (unsigned i = 0; i < n_; ++i)
      q[i] = p_[i];
    ++n_;
    delete[] p_;
    p_ = q;
  }
  unsigned size() const { return n_; }

private:
  T *p_ = nullptr;
  unsigned n_ = 0;
};
} // namespace lib

//--- use.cpp
#include <lib.h>

int get_keeps() {
  lib::bag<int> b;
  b.grow();
  b.grow();
  int &e = b.get(0); // nonotes-error {{'e' points into 'b', which a later call may move or free before 'e' is used}}
  int &f = b.get(1); // nonotes-note {{no notes for 'lib::bag::get', so the checker assumes it may move or free what 'b' holds}}
  return e + f; // nonotes-note {{'e' is used here}}
}

int grow_ends() {
  lib::bag<int> b;
  b.grow();
  int &e = b.get(0); // notes-error {{'e' points into 'b', which a later call may move or free before 'e' is used}} nonotes-error {{'e' points into 'b', which a later call may move or free before 'e' is used}}
  b.grow(); // notes-note {{this call may move or free what 'b' holds}} nonotes-note {{no notes for 'lib::bag::grow', so the checker assumes it may move or free what 'b' holds}}
  return e; // notes-note {{'e' is used here}} nonotes-note {{'e' is used here}}
}

//--- spelled.cpp
// Only a library's notes may say it: written in checked code it would be an
// unchecked claim.
struct box {
  [[clang::safe_cxx_effect(reads)]] int &get(); // expected-error {{[[clang::safe_cxx_effect]] in checked code is not allowed in Safe C++; state it for a library method in the library's API notes}}
};

//--- sys/vector
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
  void clear();
};
} // namespace __1
} // namespace std

//--- checked/own.h
#include <vector>
struct own {
  std::vector<int> v;
  int &get(int i) { return v[i]; }
  void grow() { v.clear(); }
};

//--- checked/APINotes.apinotes
---
Name: APINotes
Tags:
- Name: own
  Methods:
  - Name: grow
    SafeCXXEffect: reads

//--- own.cpp
#include "own.h"
// The note says grow() only reads; its body frees, and the body wins.
int lying_note(own &o) { // checked-error {{'e' points into 'o', which a later call may move or free before 'e' is used}}
  int &e = o.get(0);
  o.grow();          // checked-note {{this call may move or free what 'o' holds}}
  return e;          // checked-note {{'e' is used here}}
}
