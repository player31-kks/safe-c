// Under Safe C++ the invalidation error names the borrow that dangles, says
// what the call may do, and gives the fix.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class T> struct vector {
  T &operator[](unsigned long i);
  void push_back(const T &x);
};
} // namespace std

//--- use.cpp
#include <std>

int f() {
  std::vector<int> v;
  int &r = v[0];  // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  v.push_back(2); // expected-note {{this call may move or free what 'v' holds}}
  return r;       // expected-note {{'r' is used here; keep an index instead of a reference, iterator or view, or take it again after the call}}
}


// Adding a view to a container of views taken by reference changes nothing
// the container already borrows (that is the caller's): the caller follows
// the new borrow instead (safe-cxx-outparam-flow.cpp). Only the parameter
// type is refused here.
struct [[gsl::Pointer]] Ref {
  Ref(const int &x [[clang::lifetimebound]]);
};
// Refused in the body: it stores a borrow of x, which the signature does
// not name.
void put(std::vector<Ref> &v,
         const int &x) {
  v.push_back(x);
}

// Safe C++ fix notes.
// expected-error@21 {{this re-points the caller's view, reference or iterator at a borrow of something the signature}}
// expected-note@21 {{mark the parameter it comes from [[clang::lifetime_capture_by(<the parameter it is stored into>)]]}}
// expected-note@21 {{or return the new view instead, or store a copy}}
