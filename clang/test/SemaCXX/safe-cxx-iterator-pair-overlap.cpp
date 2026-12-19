// A view class constructor keeps the iterators it is given in fields, which
// its methods take to be apart: two writable iterators into one container
// are refused there, as two spans are. A library range (find, vector(first,
// last), insert(pos, first, last)) and a user function, whose body assumes
// its iterators alias, still take both ends of one range.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/lib.h
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class P> struct __bounded_iter;
template <class T> struct __bounded_iter<T *> {
  using iterator_category = int;
  using reference = T &;
  T &operator*() const;
  T *operator->() const;
  __bounded_iter &operator++();
  bool operator!=(const __bounded_iter &) const;
};
template <class T> struct [[gsl::Owner]] vector {
  using iterator = __bounded_iter<T *>;
  using const_iterator = __bounded_iter<const T *>;
  vector();
  explicit vector(size_t n);
  template <class I> vector(I first, I last);
  ~vector();
  iterator begin();
  iterator end();
  const_iterator cbegin() const;
  const_iterator cend() const;
  T *data();
  size_t size() const;
  T &operator[](size_t i);
  template <class I> iterator insert(const_iterator pos, I first, I last);
};
template <class T> struct [[gsl::Pointer]] span {
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](size_t i) const;
  T *begin() const;
  T *end() const;
};
template <class I, class T> I find(I first, I last, const T &v);
} // namespace __1
} // namespace std

//--- use.cpp
#include <lib.h>

struct Node {
  std::vector<Node> children;
  int value = 42;
};

template <class It> class Two {
  It a_, b_;

public:
  Two(It a, It b) : a_(a), b_(b) {}
  int first() const { return a_->value; }
};

template <class S> class TwoSpans {
  S a_, b_;

public:
  TwoSpans(S a, S b) : a_(a), b_(b) {}
  int first() const { return a_[0].value; }
};

int iterators() {
  std::vector<Node> d1(2);
  Two<std::vector<Node>::iterator> o{d1.begin(), d1.begin()}; // expected-error {{'d1.begin()' overlaps another argument the callee takes as a mutable borrow; a write through it could change}}
  return o.first();
}

int spans() {
  std::vector<Node> d1(2);
  std::span<Node> s(d1);
  TwoSpans<std::span<Node>> o{s, s}; // expected-error {{'s' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
  return o.first();
}

// Read-only positions may overlap.
int constIterators() {
  std::vector<Node> d1(2);
  Two<std::vector<Node>::const_iterator> o{d1.cbegin(), d1.cbegin()};
  return o.first();
}

// A user function may be given both ends of one range: its body assumes its
// iterators of one container type alias, and refuses passing them on to a
// view class constructor.
void pair(std::vector<Node>::iterator a, std::vector<Node>::iterator b);
void callPair() {
  std::vector<Node> d1(2);
  pair(d1.begin(), d1.end());
}

// A library range stays a range.
int libraryRanges() {
  std::vector<int> v(3), w(2);
  std::find(v.begin(), v.end(), 1);
  std::vector<int> x(v.begin(), v.end());
  v.insert(v.cbegin(), w.begin(), w.end());
  return x[0];
}

template <class It> int forward(It a, It b) {
  Two<It> t(a, b); // expected-error {{'b' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free}}
  return t.first();
}
int callForward() {
  std::vector<Node> d1(2);
  return forward(d1.begin(), d1.end()); // expected-note {{in instantiation of}}
}

// Safe C++ fix notes.
// expected-note@26 {{pass the object once}}
// expected-note@26 {{or copy what the call needs into a local first}}
// expected-note@33 {{pass the object once}}
// expected-note@33 {{or copy what the call needs into a local first}}
// expected-note@63 {{pass the object once}}
// expected-note@63 {{or copy what the call needs into a local first}}
