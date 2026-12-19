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
  (void)std::equal(v, v, cmpW); // expected-error {{'v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-error {{std::equal may call 'cmpW' with the same element as both arguments, and 'cmpW' takes}}
  (void)std::equal(v, v, [](View a, View b) { return a.size() == b.size(); }); // expected-error {{'v' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-error {{std::equal may call the callable with the same element as both arguments, and the}}
  (void)std::equal(c, c, cmpC);
  (void)std::equal(c, c, [](CView a, CView b) { return a.size() == b.size(); });
  (void)std::for_each(v, one);
}

// Safe C++ fix notes.
// expected-note@15 {{pass the object once}}
// expected-note@15 {{or copy what the call needs into a local first}}
// expected-note@16 {{pass the object once}}
// expected-note@16 {{or copy what the call needs into a local first}}
// expected-note@9 {{make cmpW's parameters read-only: bool cmpW(std::span<const Node> a, std::span<const}}
// expected-note@16 {{make the lambda's parameters read-only: std::span<const T> for views, const references or}}
