// A library algorithm that returns an iterator into its range argument hands
// back end() when it finds nothing. Over a range whose iterator is a raw
// pointer (std::initializer_list, a C array) nothing checks that iterator, so
// *std::ranges::find(il, 99) reads past the array. The rule looks at the
// range's iterator type, not at the algorithm or the range's name: a bounded
// iterator (vector) traps instead and stays allowed.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/algorithm
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
typedef decltype(sizeof(0)) size_t;
template <class E> class initializer_list {
  const E *b_;
  size_t n_;

public:
  constexpr const E *begin() const noexcept { return b_; }
  constexpr const E *end() const noexcept { return b_ + n_; }
  constexpr size_t size() const noexcept { return n_; }
};
inline namespace __1 {
template <class I> class __bounded_iter {
  I p_;

public:
  decltype(*I()) operator*() const;
  __bounded_iter &operator++();
  bool operator==(const __bounded_iter &) const;
};
template <class T> class vector {
  T *p_ = nullptr;

public:
  using iterator = __bounded_iter<T *>;
  using const_iterator = __bounded_iter<const T *>;
  vector(initializer_list<T>);
  __bounded_iter<T *> begin();
  __bounded_iter<const T *> begin() const;
  __bounded_iter<T *> end();
  __bounded_iter<const T *> end() const;
};
template <class I, class S> struct in_found_result {
  I in;
  S found;
};
template <class I> struct min_max_result {
  I min;
  I max;
};
namespace ranges {
struct __find {
  template <class R, class V> auto operator()(R &&r, const V &) const {
    return r.begin();
  }
};
inline constexpr __find find{};
struct __lower_bound {
  template <class R, class V> auto operator()(R &&r, const V &) const {
    return r.begin();
  }
};
inline constexpr __lower_bound lower_bound{};
struct __minmax_element {
  template <class R> auto operator()(R &&r) const {
    return min_max_result<decltype(r.begin())>{r.begin(), r.begin()};
  }
};
inline constexpr __minmax_element minmax_element{};
struct __for_each {
  template <class R, class F> auto operator()(R &&r, F f) const {
    return in_found_result<decltype(r.begin()), F>{r.begin(), f};
  }
};
inline constexpr __for_each for_each{};
struct __contains {
  template <class R, class V> bool operator()(R &&, const V &) const {
    return false;
  }
};
inline constexpr __contains contains{};
} // namespace ranges
} // namespace __1
} // namespace std

//--- use.cpp
#include <algorithm>

int find_in_list(std::initializer_list<int> il) {
  return *std::ranges::find(il, 99); // expected-error {{an iterator result of a library algorithm over a range whose iterator is a raw pointer is}}
}

int lower_in_list(std::initializer_list<int> il, const int &k) {
  auto it = std::ranges::lower_bound(il, k); // expected-error {{an iterator result of a library algorithm over a range whose iterator is a raw pointer}}
  return *it;
}

// Safe neighbours: a bounded iterator, a result that is not an iterator, and
// a result thrown away.
bool find_in_vector(const std::vector<int> &v) {
  return std::ranges::find(v, 99) == v.end();
}

int deref_in_vector(std::vector<int> &v) { return *std::ranges::find(v, 99); }

bool contains_in_list(std::initializer_list<int> il) {
  return std::ranges::contains(il, 99);
}

void visit_list(std::initializer_list<int> il) {
  std::ranges::for_each(il, [](int) {});
}

// Safe C++ fix notes.
// expected-note@4 {{convert the range to std::span or std::vector}}
// expected-note@4 {{or use std::ranges::contains or an index loop}}
// expected-note@8 {{convert the range to std::span or std::vector}}
// expected-note@8 {{or use std::ranges::contains or an index loop}}
