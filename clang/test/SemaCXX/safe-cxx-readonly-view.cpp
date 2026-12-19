// A view only reads if what it points at is const, however it is held. A
// const std::span<Node> still writes Node, so an optional or array of one
// writes too, and the call rule must treat it as a mutable argument. Only
// std::span<const Node> reads.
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
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
};
template <class T> struct optional {
  optional();
  optional(T v);
  ~optional();
  T &operator*();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
struct Node {
  std::vector<Node> children;
  int value = 0;
};

void takeOpt(std::optional<const std::span<Node>> o, const Node &n);
void takeArr(std::array<const std::span<Node>, 1> a, const Node &n);
void takeSpan(std::span<Node> s, const Node &n);
void takeConst(std::span<const Node> s, const Node &n);

void opt(std::vector<Node> &v) {
  std::optional<const std::span<Node>> o{std::span<Node>(v)};
  takeOpt(o, v[0]); // expected-error {{'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}
void arr(std::vector<Node> &v) {
  std::array<const std::span<Node>, 1> a{std::span<Node>(v)};
  takeArr(a, v[0]); // expected-error {{'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}
void span(std::vector<Node> &v) {
  std::span<Node> s(v);
  takeSpan(s, v[0]); // expected-error {{'v[0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}
void constSpan(std::vector<Node> &v) {
  std::span<const Node> s(v);
  takeConst(s, v[0]);
}

// Safe C++ fix notes.
// expected-note@14 {{pass the object once}}
// expected-note@14 {{or copy what the call needs into a local first}}
// expected-note@18 {{pass the object once}}
// expected-note@18 {{or copy what the call needs into a local first}}
// expected-note@22 {{pass the object once}}
// expected-note@22 {{or copy what the call needs into a local first}}
