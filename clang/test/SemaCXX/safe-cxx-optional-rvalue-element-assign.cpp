// *std::move(o) = t and std::move(o).value() = t replace the element of a
// std::optional of views as *o = t and o.value() = t do: the rvalue
// accessors return the same element, so the assignment is checked on o's
// variable. Through a reference to the optional it stays an error, as the
// lvalue forms are.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };
template <class T>
typename remove_reference<T>::type &&move(T &&t) noexcept {
  return static_cast<typename remove_reference<T>::type &&>(t);
}
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  T &operator[](unsigned long i);
};
template <class T> struct optional {
  optional();
  optional(T v);
  ~optional();
  T &operator*() &;
  T &&operator*() &&;
  T &value() &;
  T &&value() &&;
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(vector<U> &v [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <std>
struct Node {
  std::vector<Node> children;
  int value = 0;
};
using V = std::span<Node>;

void deref(std::vector<Node> &a, std::vector<Node> &b) {
  std::optional<V> o{V(a)};
  *o = V(b);
}
void derefRvalue(std::vector<Node> &a, std::vector<Node> &b) {
  std::optional<V> o{V(a)};
  *std::move(o) = V(b);
}
void value(std::vector<Node> &a, std::vector<Node> &b) {
  std::optional<V> o{V(a)};
  o.value() = V(b);
}
void valueRvalue(std::vector<Node> &a, std::vector<Node> &b) {
  std::optional<V> o{V(a)};
  std::move(o).value() = V(b);
}

// Through a local reference to the optional, as with the lvalue forms.
void throughReference(std::vector<Node> &b) {
  std::optional<V> o;
  std::optional<V> &r = o; // expected-error {{a non-const reference to a reference, pointer, view or iterator is not allowed; a write}}
  *r = V(b);                   // expected-error {{assigning a view through a reference is not allowed; the checker sees what a view borrows}} expected-error {{changing a container of views other than through its variable is not allowed; the checker}}
}
void throughReferenceRvalue(std::vector<Node> &b) {
  std::optional<V> o;
  std::optional<V> &r = o; // expected-error {{a non-const reference to a reference, pointer, view or iterator is not allowed; a write}}
  *std::move(r) = V(b);        // expected-error {{assigning a view through a reference is not allowed; the checker sees what a view borrows}} expected-error 2 {{changing a container of views other than through its variable is not allowed; the checker}}
}
void valueThroughReferenceRvalue(std::vector<Node> &b) {
  std::optional<V> o;
  std::optional<V> &r = o; // expected-error {{a non-const reference to a reference, pointer, view or iterator is not allowed; a write}}
  std::move(r).value() = V(b); // expected-error {{assigning a view through a reference is not allowed; the checker sees what a view borrows}} expected-error {{changing a container of views other than through its variable is not allowed; the checker}}
}

// Safe C++ fix notes.
// expected-note@28 {{use the variable itself}}
// expected-note@29 {{assign the variable that holds it}}
// expected-note@29 {{or the element (o = t, *o = t, v[i] = t)}}
// expected-note@29 {{call the method on the variable that holds the container}}
// expected-note@33 {{use the variable itself}}
// expected-note@34 {{assign the variable that holds it}}
// expected-note@34 {{or the element (o = t, *o = t, v[i] = t)}}
// expected-note@34 {{call the method on the variable that holds the container}}
// expected-note@34 {{call the method on the variable that holds the container}}
// expected-note@38 {{use the variable itself}}
// expected-note@39 {{assign the variable that holds it}}
// expected-note@39 {{or the element (o = t, *o = t, v[i] = t)}}
// expected-note@39 {{call the method on the variable that holds the container}}
