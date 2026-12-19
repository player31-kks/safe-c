// std::exchange(c, d) on containers of views returns c's old value whole and
// puts d's views into c, so it is checked as std::swap(c, d) is: d's views
// are compared with what c holds, and the returned container, built from c
// alone, is not compared with d.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };
template <class T>
typename remove_reference<T>::type &&move(T &&t) noexcept {
  return static_cast<typename remove_reference<T>::type &&>(t);
}
template <class T> T &&forward(typename remove_reference<T>::type &t) noexcept {
  return static_cast<T &&>(t);
}
template <class T> struct [[gsl::Owner]] vector {
  vector();
  vector(const vector &);
  vector(vector &&);
  vector &operator=(const vector &);
  vector &operator=(vector &&);
  ~vector();
  T &operator[](unsigned long i);
  void push_back(const T &);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(const vector<U> &v [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
template <class T> void swap(T &a, T &b) {
  T t = std::move(a);
  a = std::move(b);
  b = std::move(t);
}
template <class T, class U = T> T exchange(T &obj, U &&v) {
  T old = std::move(obj);
  obj = std::forward<U>(v);
  return old;
}
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

using V = std::span<Node>;
using C = std::vector<V>;

void separate(std::vector<Node> &a, std::vector<Node> &b) {
  C d;
  d.push_back(V(a));
  C c;
  (void)std::exchange(c, d);
  c.push_back(V(b));
}

void separate_move(std::vector<Node> &a) {
  C d;
  d.push_back(V(a));
  C c;
  (void)std::exchange(c, std::move(d));
}

void separate_keep_old(std::vector<Node> &a, std::vector<Node> &b) {
  C d;
  d.push_back(V(a));
  C c;
  c.push_back(V(b));
  C old = std::exchange(c, d);
}

void separate_swap(std::vector<Node> &a) {
  C d;
  d.push_back(V(a));
  C c;
  std::swap(c, d);
}

// The views overlap: the container may end up holding both.
void overlapping(std::vector<Node> &a) {
  C d;
  d.push_back(V(a));
  C c;
  c.push_back(V(a));
  (void)std::exchange(c, d); // expected-error 2 {{this view overlaps one already in the container; a function given the container could}} expected-error {{'d' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}

void overlapping_swap(std::vector<Node> &a) {
  C d;
  d.push_back(V(a));
  C c;
  c.push_back(V(a));
  std::swap(c, d); // expected-error 2 {{this view overlaps one already in the container; a function given the container could}} expected-error {{'d' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}

void overlapping_child(std::vector<Node> &a) { // expected-error {{'d' points into 'a', which a later call may move or free before 'd' is used}}
  C d;
  d.push_back(V(a[0].children));
  C c;
  c.push_back(V(a));
  (void)std::exchange(c, d); // expected-error 2 {{this view overlaps one already in the container; a function given the container could}} expected-error {{'d' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}} \
                             // expected-note {{this call may move or free what 'a' holds}} expected-note {{'d' is used here}}
}

// Safe C++ fix notes.
// expected-note@47 {{pass the object once}}
// expected-note@47 {{or copy what the call needs into a local first}}
// expected-note@47 {{keep views that overlap in separate containers}}
// expected-note@47 {{or store indices}}
// expected-note@47 {{keep views that overlap in separate containers}}
// expected-note@47 {{or store indices}}
// expected-note@55 {{pass the object once}}
// expected-note@55 {{or copy what the call needs into a local first}}
// expected-note@55 {{keep views that overlap in separate containers}}
// expected-note@55 {{or store indices}}
// expected-note@55 {{keep views that overlap in separate containers}}
// expected-note@55 {{or store indices}}
// expected-note@63 {{pass the object once}}
// expected-note@63 {{or copy what the call needs into a local first}}
// expected-note@63 {{keep views that overlap in separate containers}}
// expected-note@63 {{or store indices}}
// expected-note@63 {{keep views that overlap in separate containers}}
// expected-note@63 {{or store indices}}
