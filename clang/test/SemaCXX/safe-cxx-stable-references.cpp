// A call that adds to a node container (list, map, set, unordered_*), adds at
// an end of a deque, or rehashes an unordered container destroys and moves no
// element ([list.modifiers], [associative.reqmts.general], [unord.req.general],
// [deque.modifiers]). A reference, span or string_view of an element stays
// valid across it. Iterators may not (deque, rehash) and stay refused, as does
// every call that can destroy, move or assign an element.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = unsigned long;
template <class T> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view();
  const T &at(size_t i) const;
};
using string_view = basic_string_view<char>;
template <class T> struct [[gsl::Owner]] basic_string {
  basic_string();
  basic_string(const T *);
  ~basic_string();
  T &at(size_t i);
  const T &at(size_t i) const;
  operator basic_string_view<T>() const;
  basic_string &append(const basic_string &);
};
using string = basic_string<char>;
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &front();
  void push_back(const T &);
};
template <class _Tp, class _Alloc = void> struct [[gsl::Owner]] list {
  struct [[gsl::Pointer]] __list_iterator {
    _Tp &operator*() const;
    __list_iterator &operator++();
    bool operator==(const __list_iterator &) const;
  };
  using iterator = __list_iterator;
  list();
  ~list();
  _Tp &front();
  iterator begin();
  iterator end();
  void push_back(const _Tp &);
  void push_front(const _Tp &);
  template <class... A> _Tp &emplace_back(A &&...a);
  void pop_front();
  void merge(list<_Tp, _Alloc> &other);
  void swap(list &other);
  void reverse();
  void sort();
  template <class C> void sort(C comp);
};
template <class T> struct [[gsl::Owner]] deque {
  struct [[gsl::Pointer]] __deque_iterator {
    T &operator*() const;
    __deque_iterator &operator++();
    bool operator==(const __deque_iterator &) const;
  };
  using iterator = __deque_iterator;
  deque();
  ~deque();
  T &front();
  T &back();
  iterator begin();
  iterator end();
  void push_back(const T &);
  void push_front(const T &);
  void clear();
};
template <class K, class V> struct pair {
  K first;
  V second;
};
template <class K, class V> struct [[gsl::Owner]] map {
  map();
  ~map();
  V &at(const K &);
  V &operator[](const K &);
  void insert(const pair<const K, V> &);
  template <class M> void insert_or_assign(const K &, M &&);
  template <class... A> void try_emplace(const K &, A &&...);
};
template <class K> struct [[gsl::Owner]] set {
  set();
  ~set();
  const K &front_for_test();
  template <class... A> void emplace(A &&...);
};
template <class K, class V> struct [[gsl::Owner]] unordered_map {
  struct [[gsl::Pointer]] __hash_map_iterator {
    pair<const K, V> &operator*() const;
    __hash_map_iterator &operator++();
    bool operator==(const __hash_map_iterator &) const;
  };
  using iterator = __hash_map_iterator;
  unordered_map();
  ~unordered_map();
  V &at(const K &);
  iterator begin();
  iterator end();
  void insert(const pair<const K, V> &);
  void rehash(size_t);
  void reserve(size_t);
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>

// Accepted: the element the borrow names is neither destroyed nor moved.
char list_push_back() {
  std::list<std::string> c;
  const std::string &b = c.front();
  c.push_back("x");
  c.push_front("y");
  c.emplace_back("z");
  c.reverse();
  c.sort();
  return b.at(0);
}
char list_element_interior() {
  std::list<std::string> c;
  std::string_view sv = c.front();
  const char &ch = c.front().at(0);
  c.push_back("x");
  return sv.at(0) + ch;
}
int list_merge_in() {
  std::list<int> c, o;
  int &b = c.front();
  c.merge(o);
  return b;
}
int map_insert() {
  std::map<int, int> m;
  int &b = m.at(1);
  m.insert({2, 3});
  m.try_emplace(4, 5);
  return b;
}
int set_emplace() {
  std::set<int> s;
  const int &b = s.front_for_test(); // expected-error {{'std::set::front_for_test' is not allowed in Safe C++: it has no Safe C++ annotations}}
  s.emplace(2);
  return b;
}
int unordered_rehash() {
  std::unordered_map<int, int> m;
  int &b = m.at(1);
  m.insert({2, 3});
  m.rehash(100);
  m.reserve(1000);
  return b;
}
int deque_push_back() {
  std::deque<int> d;
  int &b = d.front();
  int &e = d.back();
  d.push_back(1);
  d.push_front(2);
  return b + e;
}

// Refused: the call may move or free the element the borrow names.
int vector_push_back() {
  std::vector<int> v;
  int &b = v.front(); // expected-error {{'b' points into 'v', which a later call may move or free before 'b' is used}}
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  return b; // expected-note {{'b' is used here}}
}
char string_append() {
  std::string s, t;
  char &b = s.at(0); // expected-error {{'b' points into 's'}}
  s.append(t); // expected-note {{this call may move or free what 's' holds}}
  return b; // expected-note {{'b' is used here}}
}
char list_pop_front() {
  std::list<std::string> c;
  const std::string &b = c.front(); // expected-error {{'b' points into 'c'}}
  c.pop_front(); // expected-note {{this call may move or free what 'c' holds}}
  return b.at(0); // expected-note {{'b' is used here}}
}
int deque_clear() {
  std::deque<int> d;
  int &b = d.front(); // expected-error {{'b' points into 'd'}}
  d.clear(); // expected-note {{this call may move or free what 'd' holds}}
  return b; // expected-note {{'b' is used here}}
}
// [deque.modifiers]: an insertion at either end invalidates every iterator,
// so even comparing one afterwards is undefined.
bool deque_iterator() {
  std::deque<int> d;
  std::deque<int>::iterator it = d.begin(); // expected-error {{'it' points into 'd'}}
  d.push_back(1); // expected-note {{this call may move or free what 'd' holds}}
  return it == d.end(); // expected-note {{'it' is used here}}
}
int deque_range_for() {
  std::deque<int> d;
  int n = 0;
  for (int &x : d) { // expected-error {{points into 'd'}} expected-note {{is used here}}
    d.push_back(x); // expected-note {{this call may move or free what 'd' holds}}
    n += x;
  }
  return n;
}
// [unord.req.general]: rehashing invalidates iterators.
bool unordered_iterator() {
  std::unordered_map<int, int> m;
  std::unordered_map<int, int>::iterator it = m.begin(); // expected-error {{'it' points into 'm'}}
  m.rehash(100); // expected-note {{this call may move or free what 'm' holds}}
  return it == m.end(); // expected-note {{'it' is used here}}
}
// A const reference to an iterator still holds the iterator.
bool deque_iterator_reference() {
  std::deque<int> d;
  const std::deque<int>::iterator &it = d.begin(); // expected-error {{'it' points into 'd'}}
  d.push_back(1); // expected-note {{this call may move or free what 'd' holds}}
  return it == d.end(); // expected-note {{'it' is used here}}
}
// A list keeps its iterators valid too, but node container iterators stay
// refused: insert(pos, first, last) with first and last into the container
// itself breaks a precondition ([sequence.reqmts]) the checker cannot see.
bool list_iterator() {
  std::list<int> c;
  std::list<int>::iterator it = c.begin(); // expected-error {{'it' points into 'c'}}
  c.push_back(1); // expected-note {{this call may move or free what 'c' holds}}
  return it == c.end(); // expected-note {{'it' is used here}}
}
int list_range_for() {
  std::list<int> c;
  int n = 0;
  for (int &x : c) { // expected-error {{points into 'c'}} expected-note {{is used here}}
    c.push_back(1); // expected-note {{this call may move or free what 'c' holds}}
    n += x;
  }
  return n;
}
// The elements of c move into o, which may be destroyed first.
int list_merge_out() {
  std::list<int> c, o;
  int &b = c.front(); // expected-error {{'b' points into 'c'}}
  o.merge(c); // expected-note {{this call may move or free what 'c' holds}}
  return b; // expected-note {{'b' is used here}}
}
// After a swap b points into o, which the loans do not follow.
int list_swap() {
  std::list<int> c, o;
  int &b = c.front(); // expected-error {{'b' points into 'c'}}
  c.swap(o); // expected-note {{this call may move or free what 'c' holds}}
  return b; // expected-note {{'b' is used here}}
}
// insert_or_assign assigns an element whose key is there: what it owned is
// freed.
char map_insert_or_assign() {
  std::map<int, std::string> m;
  std::string_view sv = m.at(1); // expected-error {{'sv' points into 'm'}}
  m.insert_or_assign(1, std::string("x")); // expected-note {{this call may move or free what 'm' holds}}
  return sv.at(0); // expected-note {{'sv' is used here}}
}
