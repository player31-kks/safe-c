// A call on a view class object whose fields only read (a class holding a
// string_view) does not write through what it borrows, so a comparison
// operator may pass *this and another view of the same text to it. A view
// class that can write is still compared as a writer.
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
  void clear();
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
template <class C> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view();
  int compare(basic_string_view o) const;
};
using string_view = basic_string_view<char>;
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct [[gsl::Pointer]] SP {
  std::string_view view_;
  SP(std::string_view v) : view_(v) {}
  bool operator==(const SP &other) const { return view_.compare(other.view_) == 0; }
  bool operator!=(const SP &other) const { return !(*this == other); }
};

struct [[gsl::Pointer]] BV {
  std::string_view view_;
  BV(std::string_view v) : view_(v) {}
  int compare(BV o) const { return view_.compare(o.view_); }
  friend bool operator==(BV a, BV b) { return a.compare(b) == 0; }
  friend bool operator<(BV a, BV b) { return a.compare(b) < 0; }
};

struct Node {
  std::vector<Node> children;
  int value = 0;
};

struct [[gsl::Pointer]] WV {
  std::span<Node> s_;
  WV(std::span<Node> s) : s_(s) {}
  int drop(WV o) const {
    s_[0].children.clear();
    return o.s_[0].value;
  }
};

int writer(std::vector<Node> &v) {
  WV w(v);
  return w.drop(w); // expected-error {{'w' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
}

int reader(std::string_view s) {
  SP a(s), b(s);
  BV c(s), d(s);
  return (a != b) + (c == d) + (c < d);
}

// Safe C++ fix notes.
// expected-note@34 {{pass the object once}}
// expected-note@34 {{or copy what the call needs into a local first}}
