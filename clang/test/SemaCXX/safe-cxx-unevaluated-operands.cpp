// An unevaluated operand runs nothing, so std::declval in decltype, sizeof or
// noexcept inside a function body is not a call (#215). A concept or a
// requires-expression is a compile-time bool, and what a requires-expression
// names is not evaluated (#219). Evaluated code is checked as before.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/lib.h
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class T> T &&declval() noexcept;
template <class T> concept integral = __is_integral(T);
} // namespace std

//--- use.cpp
#include <lib.h>

struct S {
  int x = 0;
  int get() const noexcept { return x; }
};

int in_function() {
  using M = decltype(std::declval<S &>().x);
  constexpr unsigned long sz = sizeof(std::declval<S &>().x);
  constexpr bool ne = noexcept(std::declval<S &>().get());
  M v = static_cast<int>(sz) + (ne ? 1 : 0);
  return v;
}

template <class T> int generic() {
  return sizeof(decltype(std::declval<T &>().get()));
}
int use_generic() { return generic<S>(); }

int evaluated() {
  return std::declval<S &>().x; // expected-error {{'declval' is not on the Safe C++ library list; the checker does not know what it keeps,}}
}

// A lambda in an unevaluated operand is still checked as a function.
int lambda_type() {
  using L = decltype([] {
    int a[2] = {};
    return a[1]; // expected-error {{'a[1]' indexes a C array or raw pointer; nothing checks that the index is in bounds}}
  });
  return sizeof(L);
}

template <class T> concept HasGet = requires(const T &v) { v.get(); };

template <class T> int concepts(const T &t) {
  int n = 0;
  if constexpr (std::integral<T>)
    n += 1;
  if constexpr (HasGet<T>)
    n += 2;
  if constexpr (requires(T v) { reinterpret_cast<long>(&v); })
    n += 4;
  constexpr bool b = HasGet<T>;
  return n + (b ? 1 : 0);
}
int use_concepts(const S &s) { return concepts(s) + concepts(1); }

int still_checked() {
  int a[2] = {};
  if constexpr (HasGet<S>)
    return a[1]; // expected-error {{'a[1]' indexes a C array or raw pointer; nothing checks that the index is in bounds}}
  return 0;
}

// Safe C++ fix notes.
// expected-note@22 {{use a standard container, algorithm or other listed alternative}}
// expected-note@29 {{use std::array, std::vector or std::span, whose operator[] is checked}}
// expected-note@52 {{use std::array, std::vector or std::span, whose operator[] is checked}}
