// A range-for loop or a library function given a range walks from begin()
// until it equals end(). With unchecked library iterators nothing else stops
// the walk, so both must come from one container. The check resolves the
// begin and end the consumer actually calls (a member, or a free function
// found by argument-dependent lookup) and accepts them when they are one
// library class's own (the class itself, or a class deriving from it that
// declares no range member of its own), or when the class forwards its whole
// range protocol to one member.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/deque
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
typedef decltype(sizeof(0)) size_t;
inline namespace __1 {
template <class T> class __deque_iterator {
  T *p_;

public:
  T &operator*() const;
  __deque_iterator &operator++();
  bool operator==(const __deque_iterator &) const;
};
template <class T> class deque {
  T *p_ = nullptr;

public:
  using iterator = __deque_iterator<T>;
  using const_iterator = __deque_iterator<const T>;
  deque();
  deque(size_t, const T &);
  iterator begin();
  const_iterator begin() const;
  iterator end();
  const_iterator end() const;
  size_t size() const;
};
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
  vector(size_t, const T &);
  iterator begin();
  iterator end();
};
namespace ranges {
struct __fill {
  template <class R, class V> void operator()(R &&, const V &) const {}
};
inline constexpr __fill fill{};
} // namespace ranges
} // namespace __1
} // namespace std

//--- use.cpp
#include <deque>

// Free begin and end found by argument-dependent lookup, one per member.
namespace mine {
struct Two {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
};
std::deque<int>::iterator begin(Two &t) { return t.a.begin(); }
std::deque<int>::iterator end(Two &t) { return t.b.end(); }
} // namespace mine
void adl() {
  mine::Two t;
  std::ranges::fill(t, 7); // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
}

// Members whose begin and end come from different fields.
struct Split {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
  std::deque<int>::iterator begin() { return a.begin(); }
  std::deque<int>::iterator end() { return b.end(); }
};
void split() {
  Split t;
  for (int &x : t) // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
    x = 7;
}

struct ConstSplit {
  std::deque<int> a = std::deque<int>(4, 1);
  std::deque<int> b = std::deque<int>(4, 2);
  std::deque<int>::const_iterator begin() const { return a.begin(); }
  std::deque<int>::const_iterator end() const { return b.end(); }
};
int constSplit() {
  const ConstSplit t;
  int n = 0;
  for (int x : t) // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
    n += x;
  return n;
}

// A class deriving from a library container that hides end() with its own.
struct DerivedEnd : std::deque<int> {
  std::deque<int> b = std::deque<int>(4, 2);
  std::deque<int>::iterator end() { return b.end(); }
};
void derivedEnd() {
  DerivedEnd t;
  std::ranges::fill(t, 7); // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
  for (int &x : t) // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
    x = 7;
}

// Accepted: the library's own range, a class forwarding both to one member,
// and a class deriving from a library container that redeclares nothing.
struct Forward {
  std::deque<int> v = std::deque<int>(4, 1);
  std::deque<int>::iterator begin() { return v.begin(); }
  std::deque<int>::iterator end() { return v.end(); }
};
struct Derived : std::deque<int> {
  int extra = 0;
};
// A range-for whose iterator checks its own bounds traps instead of running
// off a container, so its begin and end may come from different members. A
// library algorithm unwraps the iterator and stays refused.
struct BoundedSplit {
  std::vector<int> a = std::vector<int>(4, 1);
  std::vector<int> b = std::vector<int>(4, 2);
  std::vector<int>::iterator begin() { return a.begin(); }
  std::vector<int>::iterator end() { return b.end(); }
};
void boundedSplit() {
  BoundedSplit t;
  for (int &x : t)
    x = 7;
  std::ranges::fill(t, 7); // expected-error {{this class's begin() and end() may come from different containers; a loop from one to the}}
}

void ok() {
  std::deque<int> d(4, 1);
  for (int &x : d)
    x = 7;
  std::ranges::fill(d, 7);
  Forward f;
  for (int &x : f)
    x = 7;
  std::ranges::fill(f, 7);
  Derived g;
  for (int &x : g)
    x = 7;
  std::ranges::fill(g, 7);
}

// Safe C++ fix notes.
// expected-note@14 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@14 {{or use that member as the range}}
// expected-note@26 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@26 {{or use that member as the range}}
// expected-note@39 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@39 {{or use that member as the range}}
// expected-note@51 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@51 {{or use that member as the range}}
// expected-note@52 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@52 {{or use that member as the range}}
// expected-note@79 {{forward begin() and end() (and size() or data(), if any) to one member}}
// expected-note@79 {{or use that member as the range}}
