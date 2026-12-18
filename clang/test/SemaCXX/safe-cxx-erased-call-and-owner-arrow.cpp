// Calling a std::function stores nothing: a view in its signature is a
// parameter, and what the function holds was checked when it was built or
// assigned (#212). On a const std::unique_ptr, p->f and (*p).f get the same
// verdict: a read of the field is allowed, anything that could change it is
// refused (#213, #198).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/Inputs/safe-cxx-smart-ptr -isystem %S/Inputs/safe-cxx-string-view -verify %t/use.cpp

//--- sys/functional
#pragma clang system_header
namespace std {
template <class> class function;
template <class R, class... A> class function<R(A...)> {
public:
  function() noexcept;
  template <class F> function(F f);
  function(const function &);
  ~function();
  template <class F> function &operator=(F f);
  explicit operator bool() const noexcept;
  R operator()(A... a) const;
};
} // namespace std

//--- use.cpp
#include <functional>
#include <memory>
#include <string_view>

struct Policy {
  std::function<bool(std::string_view)> pred;
};

bool check(const Policy &p, std::string_view s) { return p.pred && p.pred(s); }

void construct_view(std::string_view captured) {
  // expected-error@+2 2 {{a std::function holding a reference, view, iterator or a lambda that borrows is not allowed in Safe C++}}
  // expected-error@+1 {{a lambda that borrows and may outlive the call is not allowed in Safe C++}}
  std::function<bool(std::string_view)> f = [captured](std::string_view x) { return x.size() == captured.size(); };
  (void)f;
}

void assign_view(Policy &p, std::string_view captured) {
  // expected-error@+2 2 {{a std::function holding a reference, view, iterator or a lambda that borrows is not allowed in Safe C++}}
  // expected-error@+1 {{a lambda that borrows and may outlive the call is not allowed in Safe C++}}
  p.pred = [captured](std::string_view x) { return x.size() == captured.size(); };
}

struct Inner {
  int n = 0;
  void bump() { ++n; }
  int get() const { return n; }
};

struct Impl {
  Inner inner;
  int count = 0;
  void mutate() { inner.bump(); }
};

void take_mut(Inner &i);

struct Holder {
  std::unique_ptr<Impl> impl;

  const Inner &ref_arrow() const { return impl->inner; }
  const Inner &ref_star() const { return (*impl).inner; }
  int get_arrow() const { return impl->inner.get(); }
  int get_star() const { return (*impl).inner.get(); }
  int scalar() const { return impl->count; }

  void bad_call_arrow() const { impl->inner.bump(); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_call_star() const { (*impl).inner.bump(); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_arg_arrow() const { take_mut(impl->inner); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_arg_star() const { take_mut((*impl).inner); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_method() const { impl->mutate(); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_assign_star() const { (*impl).inner = Inner(); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
  void bad_assign_arrow() const { impl->inner = Inner(); } // expected-error {{reaching a non-const object through a const std::unique_ptr is not allowed; const on the}}
};

// Safe C++ fix notes.
// expected-note@47 {{use std::unique_ptr<const T>}}
// expected-note@47 {{or a non-const unique_ptr}}
// expected-note@48 {{use std::unique_ptr<const T>}}
// expected-note@48 {{or a non-const unique_ptr}}
// expected-note@49 {{use std::unique_ptr<const T>}}
// expected-note@49 {{or a non-const unique_ptr}}
// expected-note@50 {{use std::unique_ptr<const T>}}
// expected-note@50 {{or a non-const unique_ptr}}
// expected-note@51 {{use std::unique_ptr<const T>}}
// expected-note@51 {{or a non-const unique_ptr}}
// expected-note@52 {{use std::unique_ptr<const T>}}
// expected-note@52 {{or a non-const unique_ptr}}
// expected-note@53 {{use std::unique_ptr<const T>}}
// expected-note@53 {{or a non-const unique_ptr}}
