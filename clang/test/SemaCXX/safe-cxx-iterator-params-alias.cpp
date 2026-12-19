// A caller may pass two iterators of one container type from the same
// container (they are taken as a range), so inside the function they may
// point at the same element: a change through one ends a borrow taken through
// the other.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class P> struct __bounded_iter {
  using iterator_category = int;
  P operator->() const;
  decltype(*P()) operator*() const;
  __bounded_iter &operator++();
  bool operator!=(const __bounded_iter &) const;
};
template <class I> struct reverse_iterator {
  using iterator_category = int;
  decltype(I().operator->()) operator->() const;

protected:
  I current;
};
template <class T> class vector {
  T *p_ = nullptr;

public:
  using iterator = __bounded_iter<T *>;
  iterator begin();
  iterator end();
  using reverse_iterator = std::reverse_iterator<iterator>;
  reverse_iterator rbegin();
  T &operator[](unsigned long i);
  void push_back(const T &x);
  void clear();
  unsigned long size() const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <vector>

struct A {
  std::vector<int> m_vec1;
};

template <typename T>
void foo1(T iter1, T iter2) { // expected-error {{'int_ref1' points into 'iter1', which a later call may move or free before 'int_ref1' is used}} \
                              // expected-error {{'int_ref1' points into 'iter2', which a later call may move or free before 'int_ref1' is used}}
  iter1->m_vec1.push_back(7);
  auto &int_ref1 = iter1->m_vec1[0];
  iter2->m_vec1.clear(); // expected-note 2 {{this call may move or free what}}
  int_ref1 = 9; // expected-note 2 {{used here}}
}

void call(std::vector<A> &v) {
  foo1(v.begin(), v.begin()); // expected-note {{in instantiation of}}
}

using AIt = std::vector<A>::iterator;

// Through *it as well as it->.
void deref(AIt i1, AIt i2) { // expected-error {{'r' points into 'i1'}} expected-error {{'r' points into 'i2'}}
  auto &r = (*i1).m_vec1[0];
  (*i2).m_vec1.clear(); // expected-note 2 {{this call may move or free what}}
  r = 9; // expected-note 2 {{used here}}
}

// Still allowed: walking a range, writing through both, and a change after
// the last use of a borrow.
using It = std::vector<int>::iterator;
void fill(It first, It last, int v) {
  for (; first != last; ++first)
    *first = v;
}
void touch(AIt a, AIt b) {
  a->m_vec1.push_back(1);
  b->m_vec1.push_back(2);
}
unsigned long read_then_clear(AIt a, AIt b) {
  unsigned long n = a->m_vec1.size();
  b->m_vec1.clear();
  return n;
}

// Iterators of different types (iterator, reverse_iterator) are different
// ranges: the function body assumes they do not alias, so a call may not pass
// two into one container. Into different containers is fine.
using RIt = std::reverse_iterator<AIt>;
void mixed(AIt a, RIt b);
void call_mixed(std::vector<A> &v, std::vector<A> &w) {
  RIt rv = v.rbegin(), rw = w.rbegin();
  mixed(v.begin(), rv); // expected-error {{'rv' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
  mixed(v.begin(), rw);
}

// Safe C++ fix notes.
// expected-note@53 {{pass the object once}}
// expected-note@53 {{or copy what the call needs into a local first}}
