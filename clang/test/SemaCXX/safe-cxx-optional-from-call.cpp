// A std::optional is how a function says it may have nothing to give, so a
// local initialized or assigned from a call may be empty until it is checked,
// as a std::expected from a call may hold an error. The check sits on the
// dereference itself, so every use of *o is covered: a range-for over *o,
// (*o).size(), a reference bound to *o.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/optional
#define _LIBCPP_VERSION 210000
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T>
constexpr typename remove_reference<T>::type &&move(T &&t) noexcept {
  return static_cast<typename remove_reference<T>::type &&>(t);
}
struct nullopt_t {
  explicit constexpr nullopt_t(int) {}
};
inline constexpr nullopt_t nullopt{0};
template <class T> class optional {
  T v_{};
  bool has_ = false;

public:
  optional() noexcept {}
  optional(nullopt_t) noexcept {}
  optional(const T &v) : v_(v), has_(true) {}
  optional(const optional &) = default;
  optional(optional &&) = default;
  optional &operator=(const optional &) = default;
  optional &operator=(optional &&) = default;
  ~optional() {}
  T &operator*() { return v_; }
  T *operator->() { return &v_; }
  explicit operator bool() const noexcept { return has_; }
  bool has_value() const noexcept { return has_; }
  T &value() { return v_; }
  T value_or(T d) const { return has_ ? v_ : d; }
};
template <class T, unsigned long N> struct array {
  T d[N];
  const T *begin() const { return d; }
  const T *end() const { return d + N; }
  unsigned long size() const { return N; }
};
template <class T> optional<T> make_optional(T v) { return optional<T>(v); }
} // namespace std

//--- use.cpp
#include <optional>

using Vec = std::array<int, 3>;

std::optional<Vec> get(int n);

int range_for(int n) {
  std::optional<Vec> o = get(n);
  int s = 0;
  for (int i : *o) // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
    s += i;
  return s;
}

int member_of_deref(int n) {
  std::optional<Vec> o = get(n);
  return (*o).size(); // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
}

int arrow(int n) {
  std::optional<Vec> o = get(n);
  return o->size(); // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
}

int bound_reference(int n) {
  auto o = get(n);
  const Vec &v = *o; // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
  return v.size();
}

int assigned_from_call(int n) {
  std::optional<Vec> o = Vec{};
  o = get(n);
  return (*o).size(); // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
}

int copied_from_unchecked(int n) {
  std::optional<Vec> a = get(n);
  std::optional<Vec> b = a;
  return b->size(); // expected-error {{dereferencing 'b', which may be null here is not allowed in Safe C++}}
}

int conditional(int n, bool c) {
  std::optional<Vec> o = c ? std::optional<Vec>(Vec{}) : get(n);
  return o->size(); // expected-error {{dereferencing 'o', which may be null here is not allowed in Safe C++}}
}

// Checked forms stay accepted.
int checked_if(int n) {
  std::optional<Vec> o = get(n);
  if (o)
    return (*o).size();
  return 0;
}

int checked_early_return(int n) {
  std::optional<Vec> o = get(n);
  if (!o)
    return 0;
  int s = 0;
  for (int i : *o)
    s += i;
  return s;
}

int checked_has_value(int n) {
  auto o = get(n);
  return o.has_value() ? o->size() : 0;
}

int checked_in_condition(int n) {
  if (auto o = get(n))
    return (*o).size();
  return 0;
}

int value_and_value_or(int n) {
  std::optional<Vec> o = get(n);
  std::optional<int> i = n > 0 ? std::optional<int>(n) : std::nullopt;
  return o.value().size() + i.value_or(0);
}

int with_a_value(int n) {
  std::optional<Vec> a = Vec{};
  std::optional<Vec> b = std::make_optional(Vec{});
  std::optional<Vec> c = std::move(a);
  return b->size() + c->size();
}

int copied_after_check(int n) {
  std::optional<Vec> a = get(n);
  if (!a)
    return 0;
  std::optional<Vec> b = a;
  return b->size();
}

// Parameters and members are trusted, as for smart pointers.
struct Holder {
  std::optional<Vec> o;
};
int param_and_member(std::optional<Vec> p, Holder &h) {
  std::optional<Vec> a = p;
  std::optional<Vec> b = h.o;
  return a->size() + b->size();
}
