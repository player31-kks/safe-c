// Library functions listed beside siblings with the same contract: values in,
// values out, or an output iterator checked like the other set algorithms'
// (#217). make_exception_ptr and throw_with_nested are listed, and a borrow
// stored in the exception they make stays refused (#216).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/Inputs/safe-cxx-string-view -verify %t/use.cpp

//--- sys/lib.h
#pragma clang system_header
#define _LIBCPP_VERSION 210000
namespace std {
template <class P> struct __bounded_iter {
  using iterator_category = int;
  int &operator*() const;
  __bounded_iter &operator++();
};
template <class T> struct vector {
  using iterator = __bounded_iter<T *>;
  iterator begin();
  iterator end();
  const iterator begin() const;
  const iterator end() const;
  void push_back(const T &);
};
template <class C> struct back_insert_iterator {
  explicit back_insert_iterator(C &c);
  back_insert_iterator &operator*();
  back_insert_iterator &operator++();
};
template <class C> back_insert_iterator<C> back_inserter(C &c);
template <class I1, class I2, class O>
O set_symmetric_difference(I1 f1, I1 l1, I2 f2, I2 l2, O out);

int fpclassify(double);
bool isnormal(double);
bool isgreater(double, double);
bool isgreaterequal(double, double);
bool isless(double, double);
bool islessequal(double, double);
bool islessgreater(double, double);
bool isunordered(double, double);
double nearbyint(double);
double rint(double);
double scalbn(double, int);
double scalbln(double, long);
double lerp(double, double, double);

enum class errc { invalid_argument = 22 };
class error_code {};
class error_condition {};
error_code make_error_code(errc);
error_condition make_error_condition(errc);

namespace filesystem {
class path {};
path proximate(const path &p, const path &base);
} // namespace filesystem

class exception {
public:
  virtual ~exception();
};
class exception_ptr {};
template <class E> exception_ptr make_exception_ptr(E e) noexcept;
template <class T> [[noreturn]] void throw_with_nested(T &&t);
template <class E> void rethrow_if_nested(const E &e);
} // namespace std

//--- use.cpp
#include <lib.h>
#include <string_view>

void sym_diff(const std::vector<int> &a, const std::vector<int> &b,
              std::vector<int> &out) {
  std::set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(),
                                std::back_inserter(out));
  std::set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(),
                                out.begin()); // expected-error {{an algorithm writing through a plain output iterator}}
}

int classify(double a, double b) {
  bool f = std::isnormal(a) || std::isgreater(a, b) ||
           std::isgreaterequal(a, b) || std::isless(a, b) ||
           std::islessequal(a, b) || std::islessgreater(a, b) ||
           std::isunordered(a, b);
  double v = std::nearbyint(a) + std::rint(b) + std::scalbn(a, 2) +
             std::scalbln(b, 2L) + std::lerp(a, b, 0.5);
  return std::fpclassify(a) + (f ? 1 : 0) + (v > 0.0 ? 1 : 0);
}

std::error_code ec() { return std::make_error_code(std::errc::invalid_argument); }
std::error_condition econd() {
  return std::make_error_condition(std::errc::invalid_argument);
}

std::filesystem::path prox(const std::filesystem::path &p,
                           const std::filesystem::path &base) {
  return std::filesystem::proximate(p, base);
}

struct failure : std::exception {};

std::exception_ptr make_ep() { return std::make_exception_ptr(failure()); }
void wrap() { std::throw_with_nested(failure()); }
void unwrap(const std::exception &e) { std::rethrow_if_nested(e); }

std::exception_ptr bad_make(std::string_view sv) {
  return std::make_exception_ptr(sv); // expected-error {{storing a reference, pointer, view or iterator in an exception is not allowed; the}}
}
void bad_nested(std::string_view sv) {
  std::throw_with_nested(sv); // expected-error {{storing a reference, pointer, view or iterator in an exception is not allowed; the}}
}

// Safe C++ fix notes.
// expected-note@9 {{write to std::back_inserter(out)}}
// expected-note@9 {{or use the container's assign}}
// expected-note@39 {{store a value that owns its data}}
// expected-note@42 {{store a value that owns its data}}
