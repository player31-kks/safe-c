// v.push_back(v[0]) and its relatives copy an element of the container into
// it. [sequence.reqmts] and [vector.modifiers] require that to work (LWG 526,
// 2164): the library builds the new element before it moves the old ones.
// Only an lvalue of the value type that owns its memory, and only an element
// itself (not a part of one, not a view).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> T &&move(T &t);
template <class T> struct [[gsl::Owner]] vector {
  struct iterator {
    T &operator*() const;
  };
  vector();
  ~vector();
  T &operator[](unsigned long i);
  iterator begin();
  void push_back(const T &);
  void push_back(T &&);
  template <class... A> void emplace_back(A &&...a);
  iterator insert(iterator pos, const T &);
  void append(const T &);
};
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
void mine(std::vector<Node> &v, const Node &n);

// Accepted: an element copied into its own container.
void push(std::vector<Node> &v) { v.push_back(v[0]); }
void emplace(std::vector<Node> &v) { v.emplace_back(v[0]); }

// Refused: a part of an element, which the growth may free first.
void part(std::vector<Node> &v) {
  v.push_back(v[0].children[0]); // expected-error {{'v[0].children[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could}}
}
// Refused: an element moved in; the library may assume it aliases nothing.
void moved(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  v.push_back(std::move(v[0])); // expected-error {{'std::move(v[0])' overlaps another argument the callee takes as a mutable borrow; a write through it could}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}
// Refused: a user function or another member, which may do anything with it.
void user(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  mine(v, v[0]); // expected-error {{'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}
void other_member(std::vector<Node> &v) { // expected-error {{points into 'v'}}
  v.append(v[0]); // expected-error {{'std::vector::append' is not allowed in Safe C++: it has no Safe C++ annotations}} expected-error {{'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}
// Refused: a view of the container pushed into it.
void views(std::vector<std::span<Node>> v) {
  v.push_back(v[0]); // expected-error {{this view overlaps one already in the container; a function given the container could}} expected-error {{points into 'v'}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}

// Safe C++ fix notes.
// expected-note@14 {{pass the object once}}
// expected-note@14 {{or copy what the call needs into a local first}}
// expected-note@18 {{pass the object once}}
// expected-note@18 {{or copy what the call needs into a local first}}
// expected-note@22 {{pass the object once}}
// expected-note@22 {{or copy what the call needs into a local first}}
// expected-note@25 {{pass the object once}}
// expected-note@25 {{or copy what the call needs into a local first}}
// expected-note@29 {{keep views that overlap in separate containers}}
// expected-note@29 {{or store indices}}
