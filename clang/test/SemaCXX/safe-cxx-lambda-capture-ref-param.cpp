// In a lambda's body, a reference variable of the enclosing function (a
// parameter `std::vector<Node> &w` captured by reference) borrows what it
// refers to each time it is named, as a captured local does. A change to that
// object through it ends the borrows taken from it earlier in the body.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify -verify-ignore-unexpected=note %t/use.cpp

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
  void push_back(const T &);
};
template <class C> struct [[gsl::Owner]] basic_string {
  basic_string();
  ~basic_string();
  basic_string &append(unsigned long n, C c);
};
using string = basic_string<char>;
template <class C> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view(const basic_string<C> &s [[clang::lifetimebound]]);
  unsigned long size() const;
};
using string_view = basic_string_view<char>;
template <class R, class F> void for_each(R &&r, F f);
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

struct Node {
  std::vector<Node> children;
  int value = 0;
};

int staleInAlgorithm(std::vector<Node> &v, std::vector<Node> &w) {
  int s = 0;
  std::for_each(v, [&w, &s](Node &) {
    Node &first = w[0]; // expected-error {{the result of 'first.value' points into 'w', which a later call may move or free before the result of 'first.value' is used}}
    w.push_back(Node()); // expected-note {{this call may move or free what 'w' holds}}
    s += first.value;    // expected-note {{the result of 'first.value' is used here}}
  });
  return s;
}

// Taking the element again after the change is fine.
int freshInAlgorithm(std::vector<Node> &v, std::vector<Node> &w) {
  int s = 0;
  std::for_each(v, [&w, &s](Node &) {
    w.push_back(Node());
    s += w[0].value;
  });
  return s;
}
