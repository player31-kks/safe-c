// A method of a standard view or iterator that returns a reference to its own
// class (++it, --it, sp = o) hands back the object itself, not an element of
// what it views. Returning that from a function that took the view by value
// returns a reference to the parameter, so the flow analysis rejects it.
// Elements (sp[0], sv.front(), *it, it->second) still borrow only what the
// view points into (#249), and so stay accepted.

// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#pragma clang system_header
#pragma once
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class P> class __bounded_iter {
  P p_;

public:
  using iterator_category = int;
  decltype(*P()) operator*() const;
  P operator->() const;
  __bounded_iter &operator++();
  __bounded_iter &operator--();
};
template <class P> bool operator==(__bounded_iter<P>, __bounded_iter<P>);
template <class T> class [[gsl::Owner]] vector {
  T *p_ = nullptr;

public:
  using iterator = __bounded_iter<T *>;
  using const_iterator = __bounded_iter<const T *>;
  vector();
  vector(const vector &);
  ~vector();
  iterator begin();
  iterator end();
  const_iterator begin() const;
  const_iterator end() const;
  size_t size() const;
};
template <class A, class B> struct pair {
  A first;
  B second;
};
} // namespace __1
} // namespace std

//--- sys/span
#pragma clang system_header
#include <vector>
namespace std {
inline namespace __1 {
template <class T> class [[gsl::Pointer]] span {
  T *p_ = nullptr;
  size_t n_ = 0;

public:
  span() = default;
  span(vector<T> &v [[clang::lifetimebound]]);
  span &operator=(const span &) = default;
  T &front() const;
  T &operator[](size_t i) const;
  span subspan(size_t off) const;
};
} // namespace __1
} // namespace std

//--- sys/string_view
#pragma clang system_header
namespace std {
inline namespace __1 {
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>>
class [[gsl::Pointer]] basic_string_view {
  const C *p_ = nullptr;
  size_t n_ = 0;

public:
  basic_string_view() = default;
  const C &front() const;
};
using string_view = basic_string_view<char>;
} // namespace __1
} // namespace std

//--- sys/algorithm
#pragma clang system_header
namespace std {
inline namespace __1 {
template <class It, class T> It find(It first, It last, const T &value);
} // namespace __1
} // namespace std

//--- use.cpp
#include <algorithm>
#include <span>
#include <string_view>
#include <vector>

using It = std::vector<int>::const_iterator;

// Rejected: a reference to the by-value parameter itself.

const It &pre_increment(It it) {
  return ++it; // expected-warning {{reference to stack memory associated with parameter 'it' returned}} expected-error {{stack memory associated with parameter 'it' is returned}} expected-note {{returned here}} expected-note {{result of call to 'operator++' aliases the storage of parameter 'it'}}
}

const It &pre_decrement(It it) {
  return --it; // expected-warning {{reference to stack memory associated with parameter 'it' returned}} expected-error {{stack memory associated with parameter 'it' is returned}} expected-note {{returned here}} expected-note {{result of call to 'operator--' aliases the storage of parameter 'it'}}
}

int use(const std::vector<int> &v) { return *pre_increment(v.begin()); }

const std::span<int> &span_assign(std::span<int> s) {
  return s = s.subspan(1); // expected-warning {{reference to stack memory associated with parameter 's' returned}} expected-error {{the result of 's = s.subspan(1)' points into 's', which a later call may move or free before the result of 's = s.subspan(1)' is used}} expected-note {{this call may move or free what 's' holds}} expected-note {{the result of 's = s.subspan(1)' is used here}} expected-note {{result of call to 'operator=' aliases the storage of parameter 's'}}
}

// Accepted: elements live in what the view points into.

int &span_front(std::span<int> sp) { return sp.front(); }

int &span_index(std::span<int> sp) { return sp[0]; }

const char &sv_front(std::string_view sv) { return sv.front(); }

const int &deref(It it) { return *it; }

const int &find_ref(const std::vector<int> &v, int target) {
  auto it = std::find(v.begin(), v.end(), target);
  return *it;
}

int &first_value(std::vector<std::pair<int, int>> &v) {
  return v.begin()->second;
}

// Accepted: the iterator is returned by value. (A caller's iterator cannot
// be bumped through a reference: Safe C++ bans non-const references to
// iterators and iterator fields outright.)

It next(It it) { return ++it; }
