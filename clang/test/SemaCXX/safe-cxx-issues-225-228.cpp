// A using-enum in a class no longer crashes the lifetime annotations (#225).
// NULL (__null) is the null pointer constant nullptr is, and a null deref
// through it is still caught (#226). The cmp_* siblings, to_integer and
// bad_weak_ptr are listed (#228). A C array handed to a library call names
// neither a libc++ internal nor C strings (#227).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-smart-ptr -isystem %t/sys -verify %t/use.cpp

//--- sys/std
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class T, class U> constexpr bool cmp_not_equal(T, U) noexcept { return true; }
template <class T, class U> constexpr bool cmp_greater(T, U) noexcept { return true; }
template <class T, class U> constexpr bool cmp_less_equal(T, U) noexcept { return true; }
template <class T, class U> constexpr bool cmp_greater_equal(T, U) noexcept { return true; }
enum class byte : unsigned char {};
template <class I> constexpr I to_integer(byte b) noexcept { return I(b); }
// Any std call taking the class looks for its call operators.
template <class T> T make_optional(T v) { return v; }
namespace ranges {
struct __any_of {
  template <class R, class F> bool operator()(R &&, F) const { return false; }
};
inline constexpr __any_of any_of{};
} // namespace ranges
} // namespace std

//--- use.cpp
#include <memory>
#include <std>

enum class Flag { Read, Write };
struct Permissions {
  using enum Flag;
  int bits = 0;
  Permissions() = default;
  Permissions(const Permissions &) = default;
};
Permissions copy_of(const Permissions &p) { return p; }
Permissions make_default() { return std::make_optional(Permissions{}); }

bool is_empty(const std::unique_ptr<int> &p) { return p == __null; }
std::unique_ptr<int> make_empty() { return __null; }
int bad_deref() {
  std::unique_ptr<int> p = __null;
  return *p; // expected-error {{dereferencing 'p', which may be null here}}
}

bool compare_mixed(int a, unsigned b) {
  return std::cmp_not_equal(a, b) && std::cmp_greater(b, a) &&
         std::cmp_less_equal(a, b) && std::cmp_greater_equal(b, a);
}
unsigned byte_val(std::byte b) { return std::to_integer<unsigned>(b); }

bool has_two() {
  int arr[3] = {1, 2, 3};
  // expected-error@+1 {{a raw pointer or C array handed to a std library call is not allowed in Safe C++; use std::array or std::span}}
  return std::ranges::any_of(arr, [](int v) { return v == 2; });
}
