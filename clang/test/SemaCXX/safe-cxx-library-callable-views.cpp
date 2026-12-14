// A library function calls a function or lambda it is given where the
// checker cannot see, and may pass it one object twice (std::equal over the
// same range, a comparator called with one element). A callable whose
// parameters can change their arguments is refused when it takes two or more
// of them, whether they are writable references or views taken by value.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  T &operator[](unsigned long i) const;
  unsigned long size() const;
};
template <class R, class P> bool equal(const R &a, const R &b, P p);
template <class R, class F> F for_each(const R &a, F f);
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
struct Node {
  std::vector<Node> children;
  int value = 0;
};
using View = std::span<Node>;
using CView = std::span<const Node>;

bool cmpW(View a, View b);
bool cmpC(CView a, CView b);
bool cmpR(Node &a, const Node &b);
void one(View a);

void f(const std::vector<View> &v, const std::vector<CView> &c) {
  (void)std::equal(v, v, cmpW); // expected-error {{an argument that overlaps a mutable reference argument}} expected-error {{a function taking writable references handed to a library function is not allowed in Safe C++}}
  (void)std::equal(v, v, [](View a, View b) { return a.size() == b.size(); }); // expected-error {{an argument that overlaps a mutable reference argument}} expected-error {{a callable of two or more writable reference parameters handed to a library function is not allowed in Safe C++}}
  (void)std::equal(c, c, cmpC);
  (void)std::equal(c, c, [](CView a, CView b) { return a.size() == b.size(); });
  (void)std::for_each(v, one);
}
