// A classifier that stops at a nesting depth must give the answer that
// refuses. A view class nested several classes deep that keeps a const int&
// may be built from a scalar inside emplace_back: the element then keeps the
// address of the call's temporary, as a shallow one does.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](size_t);
  template <class... A> T &emplace_back(A &&...a);
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <vector>

struct A6 {
  const int &r;
  A6(const int &x) : r(x) {}
  int get() const { return r; }
};
struct A5 {
  A6 a;
  A5(const int &x) : a(x) {}
  int get() const { return a.get(); }
};
struct A4 {
  A5 a;
  A4(const int &x) : a(x) {}
  int get() const { return a.get(); }
};
struct A3 {
  A4 a;
  A3(const int &x) : a(x) {}
  int get() const { return a.get(); }
};
struct A2 {
  A3 a;
  A2(const int &x) : a(x) {}
  int get() const { return a.get(); }
};
struct A1 {
  A2 a;
  A1(const int &x) : a(x) {}
  int get() const { return a.get(); }
};
struct Deep {
  A1 a;
  Deep(const int &x) : a(x) {}
  int get() const { return a.get(); }
};

int shallow() {
  std::vector<A6> v;
  v.emplace_back(42); // expected-error {{temporary object does not live long enough}} expected-note {{temporary object is destroyed here}}
  return v[0].get(); // expected-note {{later used here}}
}

int deep() {
  std::vector<Deep> v;
  v.emplace_back(42); // expected-error {{temporary object does not live long enough}} expected-note {{temporary object is destroyed here}}
  return v[0].get(); // expected-note {{later used here}}
}
