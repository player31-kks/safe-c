// A library header is vouched for by its author's marks, wherever it is
// found: an __unsafe function or static method, a class __unsafe, a
// [[gsl::Owner]] class and a [[gsl::Pointer]] class may be called from checked
// code whether the header comes in with -I or with -isystem. Under -isystem a
// declaration nobody marked stays refused: being in a system directory is not
// a vouch (issue #112). A [[gsl::Owner]] class that re-exports a private
// base's method with 'using Base::m;' vouches for it (issue #137). Reported in
// issues #137, #138 and #139.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/inc -verify=sys %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -I %t/inc -verify=usr %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/inc -verify %t/unmarked.cpp

//--- inc/vouched.h
#pragma once
// Stands in for libc++, the only standard library Safe C++ accepts.
#define _LIBCPP_VERSION 1

__unsafe int trusted_fn(int x);

struct Helper {
  __unsafe static int trusted_static(int x);
};

class __unsafe TrustedBox {
  const int *p_ = nullptr;
public:
  explicit TrustedBox(const int &x) { init(x); }
  int first() const { return peek(); }
private:
  __unsafe void init(const int &x) { p_ = &x; }
  __unsafe int peek() const { return p_ ? *p_ : 0; }
};

class [[gsl::Pointer]] IntView {
  const int &r_;
public:
  explicit IntView(const int &r) : r_(r) {}
  int get() const { return r_; }
  bool empty() const { return r_ == 0; }
};

class [[gsl::Owner(int)]] IntBox {
  int n_ = 0;
public:
  int size() const { return n_; }
  IntView view() const { return IntView(n_); }
};

class BaseRep {
protected:
  int size_ = 0;
public:
  int size() const { return size_; }
  bool empty() const { return size_ == 0; }
};

// The using-declarations make OwnedUsing, not BaseRep, the class that vouches.
class [[gsl::Owner(int)]] OwnedUsing : private BaseRep {
public:
  using BaseRep::size;
  using BaseRep::empty;
};

int view_size(IntView v);

namespace lib {
int unmarked_fn(int x);
struct Unmarked {
  int get() const { return 1; }
  static int make() { return 2; }
};
struct UnmarkedUsing : private Unmarked {
  using Unmarked::get;
};
} // namespace lib

//--- use.cpp
// usr-no-diagnostics
// sys-no-diagnostics
#include <vouched.h>

int use(const int &x, const IntBox &b, IntView v,
        const OwnedUsing &o) {
  TrustedBox t(x);
  return trusted_fn(1) + Helper::trusted_static(2) + t.first() + b.size() +
         b.view().get() + b.view().empty() + v.get() + view_size(v) +
         o.size() + o.empty();
}

//--- inc/rawview.h
#pragma once
class [[gsl::Pointer]] RawView {
  const int *p_;
public:
  explicit RawView(const int &r) : p_(&r) {}
  const int *ptr() const { return p_; }
};

struct RawBase {
  int a_[4] = {};
  int n_ = 0;
  const int *ptr() const { return a_; }
  void clear() { n_ = 0; }
};
class [[gsl::Owner(int)]] OwnedRaw : private RawBase {
public:
  using RawBase::ptr;
  using RawBase::clear;
  int &operator[](int i) { return a_[i]; }
};

//--- unmarked.cpp
#include <vouched.h>
#include <rawview.h>

// A view, like an owner, may not hand checked code a raw pointer.
int raw(const RawView &v) {
  return *v.ptr(); // expected-error {{a raw pointer from a [[gsl::Pointer]] class's method is not allowed; it may point one}}
}

// A method re-exported with 'using Base::m;' is held to the owner's rules.
int raw_using(const OwnedRaw &o) {
  return *o.ptr(); // expected-error {{a raw pointer from a [[gsl::Owner]] class's method is not allowed; it may point one past}}
}
int clear_using(OwnedRaw &o) { // expected-error {{'r' points into 'o', which a later call may move or free before 'r' is used}}
  int &r = o[0];
  o.clear();     // expected-note {{no notes for 'RawBase::clear', so the checker assumes it may move or free what 'o' holds}}
  return r;      // expected-note {{'r' is used here}}
}

int unmarked(const lib::Unmarked &u, const lib::UnmarkedUsing &w) {
  return lib::unmarked_fn(1) + // expected-error {{'unmarked_fn' is not on the Safe C++ library list; the checker does not know what it}}
         u.get() +             // expected-error {{'get' is not on the Safe C++ library list; the checker does not know what it keeps,}}
         lib::Unmarked::make() + // expected-error {{'make' is not on the Safe C++ library list; the checker does not know what it keeps,}}
         w.get(); // expected-error {{'get' is not on the Safe C++ library list; the checker does not know what it keeps,}}
}

// Safe C++ fix notes.
// expected-note@20 {{use a standard container, algorithm or other listed alternative}}
// expected-note@21 {{use a standard container, algorithm or other listed alternative}}
// expected-note@22 {{use a standard container, algorithm or other listed alternative}}
// expected-note@23 {{use a standard container, algorithm or other listed alternative}}

// Safe C++ fix notes.
// expected-note@6 {{use a range-for loop, an index or a method that returns a reference}}
// expected-note@11 {{use a range-for loop, an index or a method that returns a reference}}
