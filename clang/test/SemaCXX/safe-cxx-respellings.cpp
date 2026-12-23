// The rules ask what a program does, not how it is spelled: a library
// operator called by name (s.operator[](i)), a constructor inherited from a
// std class (using map::map), and a write through a same-type cast
// (static_cast<T&>(w) = ...) are checked as s[i], std::map's own constructor
// and w = ... are. Each case was accepted before, and fails under ASan.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} -std=c++23 -fsyntax-only -fsafe-cxx -ferror-limit=0 -Xclang -verify %s

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

// s[s.size()] is the terminator c_str() relies on.
int string_index_by_name() {
  std::string s(23, 'a');
  s.operator[](s.size()) = 'b'; // expected-error {{writing a std::string through [] is not allowed; s[s.size()] is its terminator, and}}
  char &c = s.operator[](s.size()); // expected-error {{writing a std::string through [] is not allowed; s[s.size()] is its terminator, and}}
  c = 'b';
  (s.operator[])(s.size()) = 'b'; // expected-error {{writing a std::string through [] is not allowed; s[s.size()] is its terminator, and}}
  return s.size();
}

struct DerivedString : std::string {
  using std::string::string;
  void f() {
    operator[](size()) = 'b'; // expected-error {{calling a library operator by name through a pointer is not allowed; the checker follows}}
  }
};

// A second owner holds a borrow; a change through the first invalidates it.
struct S {
  std::vector<int> v{1, 2, 3};
};
int shared_arrow_by_name() {
  auto a = std::make_shared<S>();
  auto b = a;
  int &r = b.operator->()->v[0]; // expected-error {{changing an object shared through std::shared_ptr is not allowed; another copy of the}}
  a.operator->()->v.push_back(4); // expected-error {{changing an object shared through std::shared_ptr is not allowed; another copy of the}}
  return r;
}
int shared_star_by_name() {
  auto p = std::make_shared<std::vector<int>>(1);
  auto q = p;
  int &r = (p.operator*())[0]; // expected-error {{changing an object shared through std::shared_ptr is not allowed; another copy of the}}
  q.operator->()->resize(1000); // expected-error {{changing an object shared through std::shared_ptr is not allowed; another copy of the}}
  q.operator*().resize(1000); // expected-error {{changing an object shared through std::shared_ptr is not allowed; another copy of the}}
  return r;
}
// The one owner may change it, however * is spelled.
int sole_owner_by_name() {
  auto p = std::make_shared<std::vector<int>>(1);
  p.operator*().resize(1000);
  return 0;
}

// An inherited constructor is the std constructor it forwards to.
using Map = std::map<int, int>;
struct DerivedMap : Map {
  using Map::Map;
  template <class U>
    requires std::is_same_v<std::remove_cvref_t<U>, Map>
  DerivedMap(U &&u) : Map(static_cast<U &&>(u)) {}
  DerivedMap() = default;
};
struct DerivedMap2 : DerivedMap {
  using DerivedMap::DerivedMap;
};
struct DerivedVector : std::vector<int> {
  using std::vector<int>::vector;
};
int inherited_range_ctor() {
  std::map<int, int> m{{1, 2}, {3, 4}};
  DerivedMap n(m.end(), m.begin()); // expected-error {{an iterator range that is not X.begin(), X.end() is not allowed; nothing checks that the}} expected-error {{passing a map, set, list or deque iterator is not allowed; its bounds are not checked, so}}
  DerivedMap2 n2(m.end(), m.begin()); // expected-error {{an iterator range that is not X.begin(), X.end() is not allowed; nothing checks that the}} expected-error {{passing a map, set, list or deque iterator is not allowed; its bounds are not checked, so}}
  DerivedMap n3{m.end(), m.begin()}; // expected-error {{an iterator range that is not X.begin(), X.end() is not allowed; nothing checks that the}} expected-error {{passing a map, set, list or deque iterator is not allowed; its bounds are not checked, so}}
  std::vector<int> v{1, 2};
  DerivedVector d(v.end(), v.begin()); // expected-error {{an iterator range that is not X.begin(), X.end() is not allowed; nothing checks that the}}
  return n.size() + n2.size() + n3.size() + d.size();
}

// A same-type cast names the variable it is given.
int cast_write_target() {
  const char *w = "";
  try {
    throw std::runtime_error(std::string(100, 'x'));
  } catch (const std::exception &e) {
    static_cast<decltype(w) &>(w) = e.what(); // expected-error {{local variable 'e' does not live long enough}}
  } // expected-note {{local variable 'e' is destroyed here}}
  return *w; // expected-note {{later used here}}
}
int nested_cast_write_target() {
  const char *w = "";
  try {
    throw std::runtime_error(std::string(100, 'x'));
  } catch (const std::exception &e) {
    static_cast<const char *&>(static_cast<const char *&>(w)) = e.what(); // expected-error {{local variable 'e' does not live long enough}}
  } // expected-note {{local variable 'e' is destroyed here}}
  return *w; // expected-note {{later used here}}
}
int comma_write_target() {
  const char *w = "";
  try {
    throw std::runtime_error(std::string(100, 'x'));
  } catch (const std::exception &e) {
    (0, w) = e.what(); // expected-warning {{left operand of comma operator has no effect}} expected-error {{local variable 'e' does not live long enough}}
  } // expected-note {{local variable 'e' is destroyed here}}
  return *w; // expected-note {{later used here}}
}
// Either variable may now borrow e; the checker follows one named object.
int conditional_write_target(bool c) {
  const char *w = "", *w2 = "";
  try {
    throw std::runtime_error(std::string(100, 'x'));
  } catch (const std::exception &e) {
    (c ? w : w2) = e.what(); // expected-error {{assigning a reference, pointer, view or iterator through ?: is not allowed; the checker}}
  }
  return *w + *w2;
}

// Safe C++ fix notes.
// expected-note@19 {{write with at(), which checks}}
// expected-note@20 {{write with at(), which checks}}
// expected-note@22 {{write with at(), which checks}}
// expected-note@29 {{use the operator on the object: (*this)[i], *x, x->m}}
// expected-note@40 {{give it one owner (std::unique_ptr)}}
// expected-note@40 {{or share it read-only with std::shared_ptr<const T>}}
// expected-note@41 {{give it one owner (std::unique_ptr)}}
// expected-note@41 {{or share it read-only with std::shared_ptr<const T>}}
// expected-note@47 {{give it one owner (std::unique_ptr)}}
// expected-note@47 {{or share it read-only with std::shared_ptr<const T>}}
// expected-note@48 {{give it one owner (std::unique_ptr)}}
// expected-note@48 {{or share it read-only with std::shared_ptr<const T>}}
// expected-note@49 {{give it one owner (std::unique_ptr)}}
// expected-note@49 {{or share it read-only with std::shared_ptr<const T>}}
// expected-note@76 {{pass the whole container}}
// expected-note@76 {{or std::span(v).subspan(i, n), to a std::ranges algorithm}}
// expected-note@76 {{erase or look up by key}}
// expected-note@76 {{or use a range-for loop or a std::ranges algorithm}}
// expected-note@77 {{pass the whole container}}
// expected-note@77 {{or std::span(v).subspan(i, n), to a std::ranges algorithm}}
// expected-note@77 {{erase or look up by key}}
// expected-note@77 {{or use a range-for loop or a std::ranges algorithm}}
// expected-note@78 {{pass the whole container}}
// expected-note@78 {{or std::span(v).subspan(i, n), to a std::ranges algorithm}}
// expected-note@78 {{erase or look up by key}}
// expected-note@78 {{or use a range-for loop or a std::ranges algorithm}}
// expected-note@80 {{pass the whole container}}
// expected-note@80 {{or std::span(v).subspan(i, n), to a std::ranges algorithm}}
// expected-note@118 {{assign each variable in its own if branch}}
