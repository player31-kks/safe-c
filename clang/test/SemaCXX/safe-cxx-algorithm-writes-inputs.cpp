// A library algorithm is taken to change or move from the elements of its
// input ranges unless it is on the list of those that only read them (find,
// count, copy's input, ...). std::move(first, last, out) was missing from the
// list of writers, so a view into a moved-from string outlived its buffer.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/Inputs/safe-cxx-string-view -verify %t/use.cpp

//--- sys/lib.h
#pragma clang system_header
#include <string_view>
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> typename remove_reference<T>::type &&move(T &&t) noexcept;
template <class P> struct __bounded_iter;
template <class T> struct __bounded_iter<T *> {
  using iterator_category = int;
  T &operator*() const;
  __bounded_iter &operator++();
  __bounded_iter operator+(long) const;
};
template <class T> struct [[gsl::Owner]] vector {
  using iterator = __bounded_iter<T *>;
  vector();
  ~vector();
  iterator begin();
  iterator end();
  T &operator[](size_t i);
  void push_back(const T &);
  void clear();
};
template <class C> struct back_insert_iterator {
  explicit back_insert_iterator(C &c);
  back_insert_iterator &operator*();
  back_insert_iterator &operator++();
};
template <class C> back_insert_iterator<C> back_inserter(C &c);
template <class I, class O> O move(I first, I last, O out);
template <class I, class O> O move_backward(I first, I last, O out);
template <class I, class O> O uninitialized_move(I first, I last, O out);
template <class I> I shift_left(I first, I last, long n);
template <class I1, class I2> I2 swap_ranges(I1 f1, I1 l1, I2 f2);
template <class I, class T> I find(I first, I last, const T &v);
template <class I, class T> long count(I first, I last, const T &v);
template <class I, class O> O copy(I first, I last, O out);
namespace ranges {
struct __move {
  template <class R, class O> O operator()(R &&r, O out) const;
};
inline constexpr __move move{};
struct __copy {
  template <class R, class O> O operator()(R &&r, O out) const;
};
inline constexpr __copy copy{};
} // namespace ranges
} // namespace std

//--- use.cpp
#include <lib.h>

using Strings = std::vector<std::string>;

std::size_t moveOut(Strings &v, Strings &w) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::move(v.begin(), v.end(), std::back_inserter(w)); // expected-note {{this call may move or free what 'v' holds}}
  w.clear();
  return sv.size(); // expected-note {{'sv' is used here}}
}

std::size_t rangesMove(Strings &v, Strings &w) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::ranges::move(v, std::back_inserter(w)); // expected-note {{this call may move or free what 'v' holds}}
  return sv.size(); // expected-note {{'sv' is used here}}
}

// Not on the library list either, so refused twice.
std::size_t moveBackward(Strings &v, Strings &w) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::move_backward(v.begin(), v.end(), w.end()); // expected-error {{'move_backward' is not on the Safe C++ library list; the checker does not know what it}} expected-note {{this call may move or free what 'v' holds}}
  return sv.size(); // expected-note {{'sv' is used here}}
}

std::size_t uninitializedMove(Strings &v, Strings &w) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::uninitialized_move(v.begin(), v.end(), w.begin()); // expected-error {{'uninitialized_move' is not on the Safe C++ library list; the checker does not know what}} expected-note {{this call may move or free what 'v' holds}}
  return sv.size(); // expected-note {{'sv' is used here}}
}

std::size_t shiftLeft(Strings &v) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::shift_left(v.begin(), v.end(), 1); // expected-error {{'shift_left' is not on the Safe C++ library list; the checker does not know what it}} expected-note {{this call may move or free what 'v' holds}}
  return sv.size(); // expected-note {{'sv' is used here}}
}

std::size_t swapRanges(Strings &v, Strings &w) { // expected-error {{'sv' points into 'v', which a later call may move or free}}
  std::string_view sv = v[0];
  std::swap_ranges(v.begin(), v.end(), w.begin()); // expected-error {{this range's two iterators may come from different containers; a loop from one to the}} expected-error {{'swap_ranges' is not on the Safe C++ library list; the checker does not know what it}} expected-note {{this call may move or free what 'v' holds}}
  return sv.size(); // expected-note {{'sv' is used here}}
}

// Neighbours that only read their input keep the view.
std::size_t findKeeps(Strings &v, const std::string &s) {
  std::string_view sv = v[0];
  std::find(v.begin(), v.end(), s);
  return sv.size();
}

std::size_t countKeeps(Strings &v, const std::string &s) {
  std::string_view sv = v[0];
  long n = std::count(v.begin(), v.end(), s);
  return sv.size() + n;
}

std::size_t copyKeepsInput(Strings &v, Strings &w) {
  std::string_view sv = v[0];
  std::copy(v.begin(), v.end(), std::back_inserter(w));
  return sv.size();
}

// std::move(x) only casts.
std::size_t castKeeps(Strings &v) {
  std::string_view sv = v[0];
  Strings::iterator it = std::move(v.begin());
  (void)it;
  return sv.size();
}

// Safe C++ fix notes.
// expected-note@21 {{use a standard container, algorithm or other listed alternative}}
// expected-note@27 {{use a standard container, algorithm or other listed alternative}}
// expected-note@33 {{use a standard container, algorithm or other listed alternative}}
// expected-note@39 {{take both ends from the same container: v.begin(), v.end()}}
// expected-note@39 {{use a standard container, algorithm or other listed alternative}}
