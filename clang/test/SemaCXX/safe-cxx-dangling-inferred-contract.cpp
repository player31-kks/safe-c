// Issue 351: Safe C++ marks a parameter lifetimebound from its function's body
// (its inferred return contract). -Wdangling does not follow that mark: a
// namespace-scope constexpr built from temporaries whose views point at string
// literals gets plain C++'s verdict, no warning. The lifetime checker still
// follows it and refuses a real dangling view. And one refusal written once
// (a parameter pack) is printed once.
// REQUIRES: system-darwin || scpp-windows-libcxx
// RUN: %clang %{safe_cxx_libcxx} --driver-mode=g++ -fsafe-cxx -std=c++20 -stdlib=libc++ -fsyntax-only -Xclang -verify %s
#include <array>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

struct Category {
  template <unsigned long M>
  constexpr Category(const char (&n)[M]) : name(n, M - 1) {}
  std::string_view name;
};

// The refusal stays (a forwarding reference to a class holding a view lets the
// callee re-point it); it is printed once, not once per argument.
template <typename... T>
constexpr auto make_array(T &&...values) // expected-error {{parameter 'values' lets the function re-point the caller's reference, pointer, view or iterator}} expected-note {{return the new view or iterator instead}} expected-note {{lifetime_capture_by(values)}}
    -> std::array<std::decay_t<std::common_type_t<T...>>, sizeof...(T)> {
  return {std::forward<T>(values)...};
}

inline constexpr auto kCats = make_array(Category("A"), Category("B")); // expected-note {{in instantiation of function template specialization}}
int count() { return static_cast<int>(kCats.size()); }

// By value: accepted, no warning.
template <typename... T>
constexpr auto make_array_by_value(T... values)
    -> std::array<std::decay_t<std::common_type_t<T...>>, sizeof...(T)> {
  return {values...};
}
inline constexpr auto kCats2 = make_array_by_value(Category("A"), Category("B"));

// Must reject: the inferred contract still ties the result to 'b'.
static std::string_view second(std::string_view a, const std::string &b) {
  return b;
}
int f() {
  std::string_view v = second("x", std::string("t")); // expected-error {{temporary object does not live long enough}} expected-note {{temporary object is destroyed here}}
  return (int)v.size(); // expected-note {{later used here}}
}
