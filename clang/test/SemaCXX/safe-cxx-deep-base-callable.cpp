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
template <class It, class F> bool all_of(It first, It last, F f);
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
// A callable whose writing operator() is inherited from far down a base chain
// still counts as writing what it is handed: the walk over bases does not give
// up by answering "read-only".


struct Node { std::vector<Node> children; int value = 0; };

struct D0 { bool operator()(Node &n) const { n.children.clear(); return true; } };
struct D1 : D0 {}; struct D2 : D1 {}; struct D3 : D2 {}; struct D4 : D3 {};
struct D5 : D4 {}; struct D6 : D5 {}; struct D7 : D6 {}; struct D8 : D7 {};
struct D9 : D8 {}; struct D10 : D9 {};

int deep(std::vector<Node> &roots) {
  Node &k = roots[0].children[0]; // expected-error@-1 {{points into 'roots', which a later call may move or free}}
  std::all_of(roots.begin(), roots.end(), D10{}); // expected-note {{this call may move or free}}
  return k.value; // expected-note {{is used here}}
}

struct R0 { bool operator()(const Node &n) const { return n.value > 0; } };
struct R1 : R0 {}; struct R2 : R1 {}; struct R3 : R2 {}; struct R4 : R3 {};

// A shallow read-only callable keeps the borrow.
int shallowRead(std::vector<Node> &roots) {
  Node &k = roots[0].children[0];
  std::all_of(roots.begin(), roots.end(), R4{});
  return k.value;
}
