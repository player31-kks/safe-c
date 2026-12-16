// An __unsafe class's destructor may change what the object borrows, so its
// implicit call (scope end, end of a full-expression, a jump or unwind out of
// the scope, a holder's destruction) ends the borrows of what it borrows, as
// an explicit non-const call does.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class T> struct [[gsl::Owner]] vector {
  T &operator[](unsigned long i);
  void clear();
};
} // namespace std

//--- use.cpp
#include <std>

struct [[gsl::Pointer]] View {
  View();
  View(const std::vector<int> &v [[clang::lifetimebound]]);
  int get() const;
};

class __unsafe Clearer {
  std::vector<int> *v_;
public:
  __unsafe explicit Clearer(std::vector<int> &v) : v_(&v) {}
  Clearer(const Clearer &) = delete;
  Clearer &operator=(const Clearer &) = delete;
  Clearer(Clearer &&) = delete;
  Clearer &operator=(Clearer &&) = delete;
  __unsafe ~Clearer() { v_->clear(); }
};

class __unsafe Outer {
  Clearer c_;
public:
  __unsafe explicit Outer(std::vector<int> &v) : c_(v) {}
};

bool use(const Clearer &);

int scope_end() {
  std::vector<int> v;
  View w;
  {
    Clearer c(v);
    w = v; // expected-error {{'w' points into 'v', which a later call may move or free before 'w' is used}}
  }        // expected-note {{'c' is destroyed here, and its destructor may change what 'v' holds}}
  return w.get(); // expected-note {{'w' is used here}}
}

int temporary() {
  std::vector<int> v;
  View w = (use(Clearer(v)), View(v)); // expected-error {{'w' points into 'v'}} expected-note {{this temporary's destructor may change what 'v' holds when it runs}}
  return w.get(); // expected-note {{'w' is used here}}
}

int loop_break() {
  std::vector<int> v;
  View w;
  for (int i = 0; i < 2; ++i) {
    Clearer c(v);
    w = v; // expected-error {{'w' points into 'v'}}
    if (i == 0)
      break; // expected-note {{'c' is destroyed here}}
  }
  return w.get(); // expected-note {{'w' is used here}}
}

int unwind() {
  std::vector<int> v;
  View w;
  try {
    Clearer c(v);
    w = v; // expected-error {{'w' points into 'v'}}
    throw 1;
  } catch (int) { // expected-note {{'c' is destroyed here}}
  }
  return w.get(); // expected-note {{'w' is used here}}
}

int field_of_holder() {
  std::vector<int> v;
  View w;
  {
    Outer o(v);
    w = v; // expected-error {{'w' points into 'v'}}
  }        // expected-note {{'o' is destroyed here}}
  return w.get(); // expected-note {{'w' is used here}}
}

int made_after() {
  std::vector<int> v;
  { Clearer c(v); }
  View w = v;
  return w.get();
}
