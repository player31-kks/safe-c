// A span parameter whose elements are themselves views (std::span<std::span<T>>,
// std::span<P> for a view class P) hands the callee borrows two levels deep. A
// write through an element ends every borrow taken through that element's
// targets, as it does for a const std::vector<P>& parameter.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>> class [[gsl::Owner]] basic_string {
public:
  basic_string();
  basic_string(unsigned long n, C c);
  basic_string(const basic_string &);
  ~basic_string();
  C &operator[](unsigned long i);
  const C &operator[](unsigned long i) const;
  basic_string &operator+=(const basic_string &);
  basic_string &assign(unsigned long n, C c);
};
using string = basic_string<char>;
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
  const T &operator[](unsigned long i) const;
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class R> span(R &&r [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
  T &front() const;
  T &back() const;
  T *begin() const;
  T *end() const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

class P {
  std::string &err_;
public:
  P(std::string &e) : err_(e) {}
  const std::string &get() const { return err_; }
  void set_long() const { err_.assign(1000, 'z'); }
  void set_long_nc() { err_.assign(1000, 'z'); }
};

using SS = std::span<std::string>;

// Refused: span of spans, the inner string grows while c points into it.
int spanOfSpans(std::span<SS> ps) { // expected-error {{'c' points into 'ps'}}
  const std::string &r = ps[0][0];
  const char &c = r[3];
  ps[0][0] += std::string(1000, 'z'); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int spanOfConstSpans(std::span<const SS> ps) { // expected-error {{'c' points into 'ps'}}
  const std::string &r = ps[0][0];
  const char &c = r[3];
  ps[0][0] += std::string(1000, 'z'); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}

// Refused: span of a view class, written through a non-const or const method.
int viewClassNonConst(std::span<P> ps) { // expected-error {{'c' points into 'ps'}}
  const char &c = ps[0].get()[3];
  ps[0].set_long_nc(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int viewClassConstMethod(std::span<P> ps) { // expected-error {{'c' points into 'ps'}}
  const char &c = ps[0].get()[3];
  ps[0].set_long(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int constViewClass(std::span<const P> ps) { // expected-error {{'c' points into 'ps'}}
  const char &c = ps[0].get()[3];
  ps[0].set_long(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int viaNamedElement(std::span<const P> ps) { // expected-error {{'c' points into 'ps'}}
  const P &p = ps[0];
  const char &c = p.get()[3];
  p.set_long(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int viaFrontBack(std::span<const P> ps) { // expected-error {{'c' points into 'ps'}}
  const char &c = ps.front().get()[3];
  ps.back().set_long(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}
int viaRangeFor(std::span<const P> ps) { // expected-error {{'c' points into 'ps'}}
  const char &c = ps[0].get()[3];
  for (const P &p : ps)
    p.set_long(); // expected-note {{this call may move or free what 'ps' holds}}
  return c; // expected-note {{'c' is used here}}
}

// Accepted: reading only, and writing with no borrow outstanding.
int readOnly(std::span<SS> ps) {
  const std::string &r = ps[0][0];
  const char &c = r[3];
  return c + ps[0][1][2];
}
int readOnlyViewClass(std::span<const P> ps) {
  const char &c = ps[0].get()[3];
  return c + ps[0].get()[4];
}
void writeOnly(std::span<SS> ps) {
  ps[0][0] += std::string(1000, 'z');
  ps[0][0] += std::string(1000, 'z');
}
void writeOnlyViewClass(std::span<P> ps) {
  ps[0].set_long_nc();
  ps[1].set_long();
}
int writeThenRead(std::span<SS> ps) {
  ps[0][0] += std::string(1000, 'z');
  const std::string &s = ps[0][0];
  return s[3];
}
