// A base or delegated-to constructor may keep what it is given, and that part
// of the object outlives the constructor, so a by-value parameter or a
// temporary may not reach it, as it may not reach a field.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  vector(const vector &);
  ~vector();
  T &operator[](unsigned long i);
};
} // namespace std

//--- use.cpp
#include <std>

struct [[gsl::Pointer]] View {
  View(const std::vector<int> &v [[clang::lifetimebound]], int = 0);
  View(std::vector<int> v, long) : View(v) {} // expected-error {{parameter 'v' does not live long enough}} expected-note {{is destroyed here}} expected-note {{later used here}}
  View(const std::vector<int> &v [[clang::lifetimebound]], char) : View(v) {}
  int get() const;
};

class __unsafe Name {
  View w_;
public:
  __unsafe Name(const std::vector<int> &v [[clang::lifetimebound]]) : w_(v) {}
  __unsafe Name(const std::vector<int> &v [[clang::lifetimebound]], int) : w_(v) {}
  Name(std::vector<int> v) : Name(v, 0) {} // expected-error {{parameter 'v' does not live long enough}} expected-note {{is destroyed here}} expected-note {{later used here}}
  Name() : Name(std::vector<int>(), 0) {} // expected-error {{temporary object does not live long enough}} expected-note {{is destroyed here}} expected-note {{later used here}}
};

class __unsafe Tagged : public Name {
public:
  Tagged(std::vector<int> v) : Name(v, 0) {} // expected-error {{parameter 'v' does not live long enough}} expected-note {{is destroyed here}} expected-note {{later used here}}
  Tagged(const std::vector<int> &v [[clang::lifetimebound]], int) : Name(v, 0) {}
};
