// A template whose body is instantiated while a function is parsed (here for
// its auto return type, as in adb libbase's CHECK_EQ) is analyzed right then.
// Its borrow checker error must not count as an error in the caller, which
// would stop every check of the caller's own body.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> class vector {
  T *p_ = nullptr;

public:
  T &operator[](unsigned long i);
  void push_back(const T &x);
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <vector>

template <class T> auto grow(std::vector<T> &v) { // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  T &r = v[0];
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  return r; // expected-note {{used here}}
}

void caller(std::vector<int> &v, int n) {
  grow(v); // expected-note {{in instantiation of}}
  int a[2] = {1, 2};
  a[n] = 0; // expected-error {{'a[n]' indexes a C array or raw pointer; nothing checks that the index is in bounds}}
}

// The same lines in a function with no such call are refused too.
void alone(int n) {
  int a[2] = {1, 2};
  a[n] = 0; // expected-error {{'a[n]' indexes a C array or raw pointer; nothing checks that the index is in bounds}}
}

// Safe C++ fix notes.
// expected-note@12 {{use std::array, std::vector or std::span, whose operator[] is checked}}
// expected-note@18 {{use std::array, std::vector or std::span, whose operator[] is checked}}
