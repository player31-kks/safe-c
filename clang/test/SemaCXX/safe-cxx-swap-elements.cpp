// std::swap(a, b) and a.swap(b) may be given two elements of one container:
// [swappable.requirements] lets both name one object, and exchanging two
// elements moves nothing the container owns. One argument inside the other
// (a container and a part of one of its elements) stays refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> T &&move(T &t);
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
  void swap(vector &o);
};
template <class T> void swap(T &a, T &b);
template <class T> struct [[gsl::Pointer]] span {
  span();
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct Node {
  std::vector<Node> children;
};
void mine(std::vector<int> &a, std::vector<int> &b);

// Accepted: two elements, of scalars or of containers.
void ints(std::vector<int> &v, int i, int j) { std::swap(v[i], v[j]); }
void rows(std::vector<std::vector<int>> &vv, int i, int j) {
  std::swap(vv[i], vv[j]);
  vv[i].swap(vv[j]);
}
void nodes(std::vector<Node> &v, int i, int j) { std::swap(v[i], v[j]); }

// Refused: one argument inside the other.
void nested(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  std::swap(v, v[0].children); // expected-error {{'v[0].children' overlaps another argument the callee takes as a mutable borrow; a write through it could}} expected-note {{this call may move or free}} expected-note {{is used here}}
}
void nested_member(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  v.swap(v[0].children); // expected-error {{'v[0].children' overlaps another argument the callee takes as a mutable borrow; a write through it could}} expected-note {{this call may move or free}} expected-note {{is used here}}
}
void child_and_parent(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  std::swap(v[0], v[0].children[0]); // expected-error {{'v[0].children[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could}} expected-note {{this call may move or free}} expected-note {{is used here}}
}
// Refused: a user function, which may do anything with two aliases.
void user(std::vector<std::vector<int>> &vv) {
  mine(vv[0], vv[1]); // expected-error {{'vv[1]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}
// Refused: elements that are views (they may hold borrows inside).
void views(std::vector<std::span<int>> v) {
  std::swap(v[0], v[1]); // expected-error {{'v[1]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}} expected-error {{'v[0]' is passed to be changed, and it holds a reference, view or iterator; the callee}}
}

// Safe C++ fix notes.
// expected-note@18 {{pass the object once}}
// expected-note@18 {{or copy what the call needs into a local first}}
// expected-note@21 {{pass the object once}}
// expected-note@21 {{or copy what the call needs into a local first}}
// expected-note@24 {{pass the object once}}
// expected-note@24 {{or copy what the call needs into a local first}}
// expected-note@28 {{copy the element into a temporary first: write 'std::vector<int>(vv[1])' instead}}
// expected-note@32 {{copy the element into a temporary first: write 'std::span<int>(v[1])' instead}}
// expected-note@32 {{assign the new value where it is declared}}
