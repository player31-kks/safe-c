// A library you don't control (c10::ArrayRef in PyTorch, a container library)
// says nothing about its classes in its headers. An APINotes.apinotes file next
// to them, read with -fapinotes, marks one as a view or an owner, as if
// [[gsl::Pointer]] or [[gsl::Owner]] were written on it. Without the file the
// same classes are refused; with it, correct uses compile and the borrow rules
// still catch the bugs.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/sys -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify=nonotes %t/plain.cpp

//--- sys/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: array_ref
        SafeCXXKind: view
      - Name: vec
        SafeCXXKind: owner

//--- sys/lib.h
#pragma once
namespace lib {
template <class T> class vec {
public:
  vec() {}
  vec(const vec &) = delete;
  ~vec() { delete[] p_; }
  void push_back(const T &x) { T *q = new T[n_ + 1]; for (unsigned i = 0; i < n_; ++i) q[i] = p_[i]; q[n_++] = x; delete[] p_; p_ = q; }
  T &operator[](unsigned i) { return p_[i]; }
  const T &operator[](unsigned i) const { return p_[i]; }
  unsigned size() const { return n_; }
  const T *begin() const { return p_; }
  const T *end() const { return p_ + n_; }
private:
  T *p_ = nullptr;
  unsigned n_ = 0;
};

template <class T> class array_ref {
public:
  array_ref(const vec<T> &v) : p_(v.begin()), n_(v.size()) {}
  unsigned size() const { return n_; }
  const T *begin() const { return p_; }
  const T *end() const { return p_ + n_; }
private:
  const T *p_;
  unsigned n_;
};
} // namespace lib

//--- use.cpp
#include <lib.h>

int sum(lib::array_ref<int> r) {
  int s = 0;
  for (int x : r)
    s += x;
  return s;
}

int ok() {
  lib::vec<int> v;
  v.push_back(1);
  return sum(v) + v[0];
}

int view_then_push() {
  lib::vec<int> v;
  v.push_back(1);
  lib::array_ref<int> r(v); // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  v.push_back(2); // expected-note {{no notes for 'lib::vec::push_back', so the checker assumes it may move or free what 'v' holds}}
  return sum(r); // expected-note {{'r' is used here}}
}

int element_then_push() {
  lib::vec<int> v;
  v.push_back(1);
  int &e = v[0]; // expected-error {{'e' points into 'v', which a later call may move or free before 'e' is used}}
  v.push_back(2); // expected-note {{no notes for 'lib::vec::push_back', so the checker assumes it may move or free what 'v' holds}}
  return e; // expected-note {{'e' is used here}}
}

//--- plain.cpp
// Without the notes file, the same library is unknown to the checker.
#include <lib.h>

int f() {
  lib::vec<int> v; // nonotes-error {{'v' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}} nonotes-error {{a temporary of a class that holds a borrow}} nonotes-error {{'vec' is not on the Safe C++ library list; the checker does not know what it keeps,}}
  v.push_back(1); // nonotes-error {{'push_back' is not on the Safe C++ library list; the checker does not know what it keeps,}}
  return v[0]; // nonotes-error {{'operator[]' is not on the Safe C++ library list; the checker does not know what it}}
}

// Safe C++ fix notes.
// nonotes-note@5 {{keep the reference, view or iterator in a variable of its own}}
// nonotes-note@5 {{use a standard container, algorithm or other listed alternative}}
// nonotes-note@6 {{use a standard container, algorithm or other listed alternative}}
// nonotes-note@7 {{use a standard container, algorithm or other listed alternative}}
// nonotes-note@5 {{use your own class with [[clang::lifetime_params(a)]]}}
