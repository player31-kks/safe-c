// Moving a smart pointer out of a container or tuple element leaves an empty
// owner inside something that still reaches it: v[1] or std::get<0>(t) finds
// it again, and use after move only follows the moved expression's own
// variable. As for a non-null member, the move is refused; std::exchange puts
// a new value in. Elements with no null state (an int, a string, a vector)
// are still valid once moved from, so moving them stays allowed.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-smart-ptr -isystem %t/sys -verify %t/use.cpp

//--- sys/containers
namespace std {
using size_t = decltype(sizeof(0));
template <class T, size_t N> struct array {
  T d[N];
  T &operator[](size_t i) { return d[i]; }
  T &at(size_t i) { return d[i]; }
  T &front() { return d[0]; }
  T &back() { return d[N - 1]; }
  T *begin() { return d; }
  T *end() { return d + N; }
};
template <class T> class deque {
  T *b_ = nullptr;
  size_t n_ = 0;

public:
  T &operator[](size_t i) { return b_[i]; }
  T &back() { return b_[n_ - 1]; }
  void pop_back() { --n_; }
};
template <class A, class B> struct pair {
  A first;
  B second;
};
template <class A, class B> struct tuple {
  A a;
  B b;
};
template <size_t I, class A, class B> A &get(tuple<A, B> &t) { return t.a; }
template <class A, class B> tuple<A, B> make_tuple(A &&a, B &&b);
} // namespace std

//--- use.cpp
#include <memory>
#include <containers>

int tuple_get(std::tuple<std::unique_ptr<int>, double> &t) {
  std::unique_ptr<int> x = std::move(std::get<0>(t)); // expected-error {{moving out of element 'std::get<0>(t)' is not allowed in Safe C++; it would be empty while its container can still reach it; use std::exchange(std::get<0>(t), std::make_unique(...)) to take it and put a new value in}}
  return *x;
}

int array_subscript(std::array<std::unique_ptr<int>, 5> &data, int i) {
  std::unique_ptr<int> y = std::move(data[i]); // expected-error {{moving out of element 'data[i]' is not allowed in Safe C++}}
  return *y + *data[1];
}

void array_accessors(std::array<std::shared_ptr<int>, 2> &a) {
  std::shared_ptr<int> x = std::move(a.at(0)); // expected-error {{moving out of element 'a.at(0)' is not allowed in Safe C++; it would be empty while its container can still reach it; use std::exchange(a.at(0), std::make_shared(...))}}
  std::shared_ptr<int> y = std::move(a.front()); // expected-error {{moving out of element 'a.front()'}}
  std::shared_ptr<int> z = std::move(a.back()); // expected-error {{moving out of element 'a.back()'}}
}

void deque_back(std::deque<std::unique_ptr<int>> &v) {
  std::unique_ptr<int> y = std::move(v.back()); // expected-error {{moving out of element 'v.back()'}}
  v.pop_back();
}

void pair_member(std::pair<std::unique_ptr<int>, int> &p) {
  std::unique_ptr<int> x = std::move(p.first); // expected-error {{moving out of element 'p.first'}}
}

// An accessor that hands out a reference to a member is the same place.
struct Node {
  std::unique_ptr<int> _Nullable kid;
  std::unique_ptr<int> &child() { return kid; }
};
void accessor(Node &n) {
  std::unique_ptr<int> x = std::move(n.child()); // expected-error {{moving out of element 'n.child()'}}
}

// Allowed: std::exchange puts a new value in; elements with no null state (a
// container, an int); a function that declares its result _Nullable; a local.
std::unique_ptr<int> _Nullable &slot(std::array<std::unique_ptr<int>, 5> &a);
void allowed(std::array<std::unique_ptr<int>, 5> &a,
             std::array<std::deque<int>, 2> &s, std::deque<int> &vi,
             std::pair<int, std::unique_ptr<int>> &p) {
  std::unique_ptr<int> x = std::exchange(a[0], std::make_unique<int>(1));
  std::deque<int> t = std::move(s[0]);
  int i = std::move(vi[0]);
  int u = std::move(p.first);
  std::unique_ptr<int> _Nullable w = std::move(slot(a));
  std::unique_ptr<int> l = std::make_unique<int>(2);
  std::unique_ptr<int> m = std::move(l);
}
