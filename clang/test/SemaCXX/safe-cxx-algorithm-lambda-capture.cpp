// A lambda passed straight to a standard algorithm may change what it
// captures by reference: [algorithms.requirements] has the algorithm call it
// only before it returns, keeping no copy, so each capture is a borrow for
// the call. Each such place is checked as a mutable argument of the call:
// it may not overlap the range, anything inside an argument, or another
// capture, and the call invalidates borrows into it.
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
  void push_back(const T &);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class R> span(R &&r [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
template <class R, class F> void for_each(R &&r, F f);
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

// Accepted: the lambda appends to another vector.
void other(std::vector<int> &v, std::vector<int> &out) {
  std::for_each(v, [&](int x) { out.push_back(x); });
}

// Refused: the lambda grows the range the algorithm walks.
void itself(std::vector<int> &v) {
  std::for_each(v, [&](int x) { v.push_back(x); }); // expected-error {{'&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}
// Refused: a borrow into the captured vector is held across the call.
int held(std::vector<int> &v, std::vector<int> &out) { // expected-error {{'r' points into 'out'}}
  int &r = out[0];
  std::for_each(v, [&](int x) { out.push_back(x); }); // expected-note {{this call may move or free what 'out' holds}}
  return r; // expected-note {{'r' is used here}}
}
// Refused: the elements of the range view the captured vector.
void inside() {
  std::vector<int> out;
  std::vector<std::span<int>> spans;
  spans.push_back(std::span<int>(out)); // expected-error {{'spans' points into 'out'}}
  std::for_each(spans, [&](std::span<int> s) { out.push_back(s[0]); }); // expected-error {{'&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-note {{this call may move or free what 'out' holds}} expected-note {{'spans' is used here}}
}
// Refused: a view of the vector captured by copy next to the vector.
void captured_view(std::vector<int> &v, std::vector<int> &out) { // expected-error {{points into 'out'}}
  std::span<const int> sv(out);
  std::for_each(v, [&out, sv](int x) { out.push_back(x + sv[0]); }); // expected-error {{'sv' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-note {{this call may move or free what 'out' holds}} expected-note {{is used here}}
}
// Refused: the captures are arguments of the call too, compared with each
// other: v grows while e, captured next to it, points into it.
void two_captures(std::vector<int> &v, std::vector<int> &w) { // expected-error {{points into 'v'}}
  int &e = v[0];
  std::for_each(w, [&](int) { v.push_back(1); (void)e; }); // expected-error {{'&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}
void const_capture(std::vector<int> &v, std::vector<int> &w) { // expected-error {{points into 'v'}}
  const int &e = v[0];
  std::for_each(w, [&](int) { v.push_back(1); (void)e; }); // expected-error {{'&' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}
// Refused: a lambda kept in a variable, or given to a function of ours.
void stored(std::vector<int> &v, std::vector<int> &out) {
  auto f = [&](int x) { out.push_back(x); }; // expected-error {{a lambda that borrows and may outlive the call is not allowed in Safe C++}} expected-error {{'f' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}}
  std::for_each(v, f);
}
template <class F> void mine(F f);
void user(std::vector<int> &out) {
  mine([&](int x) { out.push_back(x); }); // expected-error {{a lambda that borrows and may outlive the call is not allowed in Safe C++}}
}

// Safe C++ fix notes.
// expected-note@10 {{pass the object once}}
// expected-note@10 {{or copy what the call needs into a local first}}
// expected-note@23 {{pass the object once}}
// expected-note@23 {{or copy what the call needs into a local first}}
// expected-note@28 {{pass the object once}}
// expected-note@28 {{or copy what the call needs into a local first}}
// expected-note@34 {{pass the object once}}
// expected-note@34 {{or copy what the call needs into a local first}}
// expected-note@38 {{pass the object once}}
// expected-note@38 {{or copy what the call needs into a local first}}
// expected-note@42 {{keep the reference, view or iterator in a variable of its own}}
// expected-note@42 {{use your own class with [[clang::lifetime_params(a)]]}}
