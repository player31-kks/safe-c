// A lambda with no captures holds nothing, so neither its conversion to a
// function pointer nor its call operator's result borrows from the closure
// object (#247). A lambda that captures still lends what it holds, and a
// captureless one still lends what its arguments hold.

// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/string_view
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
using size_t = decltype(sizeof(0));
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>> class basic_string;
template <class C, class T = char_traits<C>>
class [[gsl::Pointer]] basic_string_view {
  const C *p_ = nullptr;
  size_t n_ = 0;

public:
  constexpr basic_string_view() = default;
  constexpr basic_string_view(const C *s) : p_(s), n_(__builtin_strlen(s)) {}
  basic_string_view(const basic_string<C, T> &s [[clang::lifetimebound]]);
  constexpr basic_string_view substr(size_t pos, size_t n) const {
    basic_string_view r;
    r.p_ = p_ + pos;
    r.n_ = n;
    return r;
  }
};
template <class C, class T> class [[gsl::Owner]] basic_string {
  C buf_[16] = {};

public:
  basic_string() = default;
  basic_string(const C *) {}
  basic_string(const basic_string &) {}
  ~basic_string() {}
};
using string = basic_string<char>;
using string_view = basic_string_view<char>;
} // namespace __1
} // namespace std

//--- sys/array
#pragma clang system_header
namespace std {
inline namespace __1 {
template <class T, size_t N> struct array {
  T elems_[N];
  constexpr T &operator[](size_t i) { return elems_[i]; }
  constexpr const T &operator[](size_t i) const { return elems_[i]; }
  constexpr size_t size() const { return N; }
};
} // namespace __1
} // namespace std

//--- sys/utility
#pragma clang system_header
namespace std {
inline namespace __1 {
template <class T> constexpr const T &as_const(T &t) noexcept { return t; }
} // namespace __1
} // namespace std

//--- use.cpp
#include <string_view>
#include <array>
#include <utility>

int call(int (*fn)(int)) {
  return fn(1);
}

int fn_ptr_from_captureless_lambda() {
  int (*p)(int) = [](int x) { return x + 1; };
  return call(p);
}

std::string_view view_from_captureless_iife() {
  std::string_view sv = []() -> std::string_view { return "hello"; }();
  return sv;
}

std::string_view view_from_named_captureless_lambda() {
  auto l = []() -> std::string_view { return "hello"; };
  std::string_view sv = l();
  return sv;
}

constexpr std::array<std::string_view, 2> kFull = {"January", "February"};

std::string_view short_month() {
  static constexpr std::array<std::string_view, 2> kShort = []() {
    std::array<std::string_view, 2> out{};
    for (std::size_t i = 0; i < kFull.size(); ++i) {
      out[i] = kFull[i].substr(0, 3);
    }
    return out;
  }();
  return kShort[0];
}

// A capture by reference lends the captured local.
std::string_view f() { std::string s = "x"; return [&s]() -> std::string_view { return s; }(); } // expected-warning {{returning address of local temporary object}} expected-error {{stack memory associated with local variable 's' is returned}} expected-error {{stack memory associated with temporary object is returned}} expected-error {{capturing a non-const object by reference is not allowed; the lambda could change it}} expected-note 2 {{returned here}}
std::string_view f_const() { std::string s = "x"; return [&s = std::as_const(s)]() -> std::string_view { return s; }(); } // expected-warning {{returning address of local temporary object}} expected-error {{stack memory associated with local variable 's' is returned}} expected-error {{stack memory associated with temporary object is returned}} expected-note 2 {{returned here}}

// A capture by copy lives in the closure: the view borrows the closure.
std::string_view g() { std::string s = "x"; auto l = [s]() -> std::string_view { return s; }; return l(); } // expected-warning {{address of stack memory associated with local variable 'l' returned}} expected-error {{stack memory associated with local variable 'l' is returned}} expected-note {{returned here}}

// A captureless lambda's result still borrows its arguments.
std::string_view from_arg() {
  auto l = [](const std::string &s) -> std::string_view { return s; };
  return l(std::string("x")); // expected-error {{stack memory associated with temporary object is returned}} expected-note {{returned here}}
}
std::string_view from_arg_iife() {
  return [](const std::string &s) -> std::string_view { return s; }(std::string("x")); // expected-error {{stack memory associated with temporary object is returned}} expected-note {{returned here}}
}

// Safe C++ fix notes.
// expected-note@39 {{capture it as const, e.g. [&x = std::as_const(x)]}}
// expected-note@39 {{or by value}}
