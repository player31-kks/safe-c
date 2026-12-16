// A borrow with no name of its own (the result of g[0] passed straight to a
// call) is quoted in the error, not called "this".
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
  const T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <vector>

void f1(const int &x, const int &y);

struct Grid {
  std::vector<int> v;
  int &operator[](int i) { return v[i]; }
  const int &operator[](int i) const { return v[i]; }
};

void two(Grid g) {
  f1(g[0], // expected-error {{the result of 'g[0]' points into 'g', which a later call may move or free before the result of 'g[0]' is used}} \
              expected-note {{the result of 'g[0]' is used here}}
     g[1]); // expected-note {{this call may move or free what 'g' holds}}
}

// Through a const view the const operator[] is chosen, so nothing is freed.
void viaConst(const Grid &g) { f1(g[0], g[1]); }
