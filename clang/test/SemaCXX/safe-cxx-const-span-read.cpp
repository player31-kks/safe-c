// std::span<const T> built from a non-const container only reads it:
// [span.cons] initializes the span from ranges::data(r) and ranges::size(r),
// which neither move nor free the elements. So it is a shared borrow, even
// though the constructor takes R&&. A writable span stays a mutable borrow.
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
  T *data();
  unsigned long size() const;
  void push_back(const T &);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class R> span(R &&r [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

int g(std::span<const int> s);
void h(std::span<const int> s, std::vector<int> &v);

// Accepted: two read-only spans of one container, and one passed on while
// another is live.
int two(std::vector<int> &v) {
  std::span<const int> a(v);
  std::span<const int> b(v);
  return a[0] + b[1];
}
int passed(std::vector<int> &v) {
  std::span<const int> a(v);
  return g(v) + a[0];
}

// Refused: a writable span is still a mutable borrow of the container.
int writable(std::vector<int> &v) { // expected-error {{'a' points into 'v'}}
  std::span<const int> a(v);
  std::span<int> b(v); // expected-note {{this call may move or free what 'v' holds}}
  return a[0] + b[1]; // expected-note {{'a' is used here}}
}
// Refused: growing the container while a read-only span of it is live.
int grows(std::vector<int> &v) { // expected-error {{'a' points into 'v'}}
  std::span<const int> a(v);
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  return a[0]; // expected-note {{'a' is used here}}
}
// Refused: a read-only span next to the same container by mutable reference.
void overlap(std::vector<int> &v) { // expected-error {{points into 'v'}}
  h(std::span<const int>(v), v); // expected-error {{'v' overlaps another argument the call can write through; the write could change or free}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}

// Safe C++ fix notes.
// expected-note@32 {{pass the object once}}
// expected-note@32 {{or copy what the call needs into a local first}}
