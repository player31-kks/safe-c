// A [[gsl::Owner]] container from a system header is trusted like the
// standard library: its own raw storage, destructor, copies and swap need no
// '__unsafe' or annotations, its methods that return a reference borrow the
// object (Rust's elision rule), and a non-const method with a const twin
// (operator[], front) does not end other borrows into it. Checked code that
// uses it keeps every check, and may not take a raw pointer from it: any of
// them may be end().
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vec.h
#pragma once
template <class T> class [[gsl::Owner]] vec {
public:
  vec() {}
  vec(const vec &o) { for (unsigned i = 0; i < o.n_; ++i) push_back(o.p_[i]); }
  vec &operator=(const vec &o) { if (this != &o) { n_ = 0; for (unsigned i = 0; i < o.n_; ++i) push_back(o.p_[i]); } return *this; }
  ~vec() { delete[] p_; }
  void swap(vec &o) { T *p = p_; p_ = o.p_; o.p_ = p; unsigned n = n_; n_ = o.n_; o.n_ = n; }
  void push_back(const T &x) { T *q = new T[n_ + 1]; for (unsigned i = 0; i < n_; ++i) q[i] = p_[i]; q[n_++] = x; delete[] p_; p_ = q; }
  T &operator[](unsigned i) { return p_[i]; }
  const T &operator[](unsigned i) const { return p_[i]; }
  T *begin() { return p_; }
  T *end() { return p_ + n_; }
  const T *begin() const { return p_; }
  const T *end() const { return p_ + n_; }
private:
  T *p_ = nullptr;
  unsigned n_ = 0;
};
template <class T> T &first(vec<T> &v) { return v[0]; }
template <class T> T *first_ptr(vec<T> &v) { return v.begin(); }
// Stands in for libc++, the only standard library Safe C++ accepts.
#define _LIBCPP_VERSION 1
namespace std {
template <class T> T &&move(T &t) { return static_cast<T &&>(t); }
}

//--- use.cpp
#include <vec.h>

int ok(vec<int> &v) {
  int &a = v[0];
  int &b = v[1];
  a += b;
  int s = 0;
  for (int x : v)
    s += x;
  vec<int> w = v;
  w = v;
  vec<int> m = std::move(w);
  vec<int> z;
  m.swap(z);
  return s + a + first(v);
}

int across_push(vec<int> &v) { // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  int &r = first(v);
  v.push_back(1);    // expected-note {{no notes for 'vec::push_back', so the checker assumes it may move or free what 'v' holds}}
  return r;          // expected-note {{'r' is used here}}
}

int raw(vec<int> &v) {
  int n = *v.end();      // expected-error {{a raw pointer from a [[gsl::Owner]] class's method is not allowed; it may point one past}}
  return n + *first_ptr(v); // expected-error {{'first_ptr' is not on the Safe C++ library list; the checker does not know what it keeps,}}
}

// Safe C++ fix notes.
// expected-note@26 {{use a standard container, algorithm or other listed alternative}}

// Safe C++ fix notes.
// expected-note@25 {{use a range-for loop, an index or a method that returns a reference}}
