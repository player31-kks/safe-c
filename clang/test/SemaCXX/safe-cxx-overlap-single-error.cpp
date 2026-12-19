// Building a std::span from a container moves and frees nothing ([span.cons]:
// data() and size() only), so a second span of v does not end the first.
// Two spans of v passed to one call get the overlap error once, not a second
// error saying the second span's constructor may free v. Calls that can grow
// or free v, and writes through a span into v's elements, stay refused.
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
  T *begin();
  T *end();
  T *data();
  unsigned long size() const;
  void push_back(const T &);
  void clear();
};
template <class C> struct [[gsl::Owner]] basic_string {
  basic_string();
  ~basic_string();
  unsigned long size() const;
};
using string = basic_string<char>;
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class R> span(R &&r [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
  T *begin() const;
  T *end() const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

using VV = std::vector<std::vector<int>>;

void walk(std::span<std::vector<int>> a, std::span<std::vector<int>> b);
void mv(std::span<std::string> a, std::span<std::string> b);
void grow(std::vector<int> &v);
void both(VV &v, std::span<std::vector<int>> s);
void write(std::span<std::vector<int>> s);

// One error each: the overlap.
void callA(VV &v) {
  std::span<std::vector<int>> s1(v), s2(v);
  walk(s1, s2); // expected-error {{'s2' overlaps another argument the callee takes as a mutable borrow}}
}
void callB(std::vector<std::string> &v) {
  mv(std::span<std::string>(v), std::span<std::string>(v)); // expected-error {{'std::span<std::string>(v)' overlaps another argument the callee takes as a mutable borrow}}
}

// Accepted: two spans of one vector, both read after.
int twoSpans(std::vector<int> &v) {
  std::span<int> s1(v);
  std::span<int> s2(v);
  return s1[0] + s2[0];
}

// Refused: growing v while a span of it is used after.
int pushBack(std::vector<int> &v) { // expected-error {{'s' points into 'v'}}
  std::span<int> s(v);
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  return s[0]; // expected-note {{'s' is used here}}
}
// Refused: v itself passed by non-const reference while a span of it is used.
int passV(std::vector<int> &v) { // expected-error {{'s' points into 'v'}}
  std::span<int> s(v);
  grow(v); // expected-note {{this call may move or free what 'v' holds}}
  return s[0]; // expected-note {{'s' is used here}}
}
// Refused: a callee taking the container and a span of it. Both errors are
// real here: both() can free v's buffer while the span is in use.
void containerAndSpan(VV &v) { // expected-error {{points into 'v'}}
  both(v, std::span<std::vector<int>>(v)); // expected-error {{overlaps another argument the callee takes as a mutable borrow}} expected-note {{this call may move or free what 'v' holds}} expected-note {{is used here}}
}

// Refused: a write through one span frees what a borrow from the other span,
// or from v, points at.
int clearThroughOther(VV &v) { // expected-error {{'x' points into 'v'}}
  std::span<std::vector<int>> a(v), b(v);
  int &x = a[0][0];
  b[0].clear(); // expected-note {{this call may move or free what 'v' holds}}
  return x; // expected-note {{'x' is used here}}
}
void loopOverOther(VV &v) { // expected-error {{'x' points into 'v'}}
  std::span<std::vector<int>> a(v), b(v);
  for (int &x : b[0]) {
    a[0].clear(); // expected-note {{this call may move or free what 'v' holds}}
    x = 1; // expected-note {{'x' is used here}}
  }
}
int clearThroughSpan(VV &v) { // expected-error {{'r' points into 'v'}}
  int &r = v[0][0];
  std::span<std::vector<int>> b(v);
  b[0].clear(); // expected-note {{this call may move or free what 'v' holds}}
  return r; // expected-note {{'r' is used here}}
}
int spanToWriter(VV &v) { // expected-error {{'r' points into 'v'}}
  int &r = v[0][0];
  std::span<std::vector<int>> b(v);
  write(b); // expected-note {{this call may move or free what 'v' holds}}
  return r; // expected-note {{'r' is used here}}
}

// SCX0001 names the const rewrite when the callee only reads through the
// overlapping parameters, and leaves it out when the body writes through one.
typedef unsigned long size_t;
size_t lengths(std::string &a, std::string &b) { return a.size() + b.size(); } // expected-note {{make 'a' and 'b' const: size_t lengths(const std::string &a, const std::string &b)}}
size_t oneWritable(std::string &a, const std::string &b) { return a.size() + b.size(); } // expected-note {{make 'a' const: size_t oneWritable(const std::string &a, const std::string &b)}}
void assign(std::string &a, std::string &b) { a = b; }
size_t lengthsNoBody(std::string &a, std::string &b);
void constFix(std::string &s) {
  lengths(s, s); // expected-error {{'s' overlaps another argument the callee takes as a mutable borrow}}
  oneWritable(s, s); // expected-error {{'s' overlaps another argument the callee takes as a mutable borrow}}
  assign(s, s); // expected-error {{'s' overlaps another argument the callee takes as a mutable borrow}}
  lengthsNoBody(s, s); // expected-error {{'s' overlaps another argument the callee takes as a mutable borrow}}
}

// Safe C++ fix notes.
// expected-note@*:* 7 {{pass the object once}}
// expected-note@*:* 7 {{or copy what the call needs into a local first}}
