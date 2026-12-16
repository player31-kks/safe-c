// The checker trusts std and reserved-name namespaces (__x, _X) as the
// library by their names. Checked code may not declare there: a class in
// namespace __mine would have its calls trusted as the library's, and a
// std::vector<My> specialization would have its begin() and end() trusted as
// one range. Specializing a customization template (hash, formatter,
// tuple_size, ...) stays allowed.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/vector
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
typedef decltype(sizeof(0)) size_t;
template <class T> struct hash;
template <class T> struct tuple_size;
inline namespace __1 {
template <class T> class vector {
  T *p_ = nullptr;

public:
  vector();
};
} // namespace __1
} // namespace std

//--- use.cpp
#include <vector>

struct My {};
template <> class std::vector<My> { // expected-error {{a specialization of a library class template is not allowed in Safe C++; it would be trusted as the library's own; write a class of our own (only hash, formatter, tuple_size and other customization templates may be specialized)}}
  int n = 0;
};
template <class T> class std::vector<const T> { // expected-error {{a specialization of a library class template}}
  int n = 0;
};
void usePartial() { std::vector<const My> v; }

namespace __mine {
struct Grower { // expected-error {{a declaration in a reserved-name namespace is not allowed in Safe C++; names starting with __ or _ and a capital are the library's; use a namespace of our own}}
  int n = 0;
};
int twice(int x) { return 2 * x; } // expected-error {{a declaration in a reserved-name namespace}}
} // namespace __mine
namespace _Mine {
struct Other { // expected-error {{a declaration in a reserved-name namespace}}
  int n = 0;
};
} // namespace _Mine

// Allowed: customization templates, and namespaces of our own.
template <> struct std::hash<My> {
  std::size_t operator()(const My &) const { return 0; }
};
template <> struct std::tuple_size<My> {
  static constexpr std::size_t value = 0;
};
namespace mine {
struct Grower {
  int n = 0;
};
int twice(int x) { return 2 * x; }
} // namespace mine
