// The kind table (clang/include/clang/Sema/SafeCXXKinds.def) only helps where
// BanVisitor walks. This puts a refused kind in every place checked code can
// appear, and each must be refused: a place that is not is code the checker
// never sees. A GNU statement expression where C++ allows one; elsewhere
// __builtin_choose_expr. Unevaluated operands (decltype, sizeof, noexcept,
// requires) run nothing and are deliberately not walked.
// RUN: rm -rf %t && split-file %s %t
// RUN: split-file %S/safe-cxx-coroutine-generator.cpp %t/co
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -isystem %t/co/sys -isystem %S/../../../safe-cxx-std -verify %t/use.cpp

//--- use.cpp
#include <safe/generator.hpp>

#define SE ({ 1; })
#define CH __builtin_choose_expr(1, 1, 2)

int body() {
  return SE; // expected-error {{('StmtExpr')}}
}

struct Init {
  int a = 0;
  int b = CH; // expected-error {{('ChooseExpr')}}
  Init() : a(SE) {} // expected-error {{('StmtExpr')}}
  Init(int) : Init() { (void)SE; } // expected-error {{('StmtExpr')}}
  void method() const { (void)SE; } // expected-error {{('StmtExpr')}}
};

struct Base {
  int v = 0;
  Base(int v) : v(v) {}
};
struct Derived : Base {
  Derived() : Base(SE) {} // expected-error {{('StmtExpr')}}
};

int defaultArg(int x = CH) { return x; } // expected-error {{('ChooseExpr')}}

int lambdas() {
  auto f = [] { return SE; }; // expected-error {{('StmtExpr')}}
  auto g = [n = SE] { return n; }; // expected-error {{('StmtExpr')}}
  auto h = [](int x = CH) { return x; }; // expected-error {{('ChooseExpr')}}
  return f() + g() + h();
}

int staticLocal() {
  static const int s = SE; // expected-error {{('StmtExpr')}}
  return s;
}

const int global = CH; // expected-error {{('ChooseExpr')}}
struct HasStatic {
  static const int m;
};
const int HasStatic::m = CH; // expected-error {{('ChooseExpr')}}

template <class T> T tmpl() {
  return SE; // expected-error {{('StmtExpr')}}
}
int useTmpl() { return tmpl<int>(); } // expected-note {{in instantiation of}}

template <class T> struct TmplClass {
  int f() { return SE; } // expected-error {{('StmtExpr')}}
};
int useTmplClass() { return TmplClass<int>().f(); } // expected-note {{in instantiation of}}

template <bool B> int constexprIf() {
  if constexpr (B)
    return SE; // expected-error {{('StmtExpr')}}
  else
    return 0;
}
int useConstexprIf() { return constexprIf<true>(); } // expected-note {{in instantiation of}}

int conditions(int n) {
  if (int c = SE) // expected-error {{('StmtExpr')}}
    return c;
  while (int c = SE) // expected-error {{('StmtExpr')}}
    return c;
  switch (int c = SE) { // expected-error {{('StmtExpr')}}
  default:
    return c;
  }
}

safe::generator<int> count(int n) {
  for (int i = 0; i < n; ++i)
    co_yield i;
}

int rangeFor() {
  int s = 0;
  for (int x : count(SE)) // expected-error {{('StmtExpr')}}
    s += x;
  for (int y = SE; y < 3; ++y) // expected-error {{('StmtExpr')}}
    s += y;
  return s;
}

int handler() {
  try {
    return 0;
  } catch (...) {
    return SE; // expected-error {{('StmtExpr')}}
  }
}

int functionTry() try {
  return SE; // expected-error {{('StmtExpr')}}
} catch (...) {
  return 0;
}

int localClass() {
  struct L {
    int f() { return SE; } // expected-error 2 {{('StmtExpr')}}
  };
  return L().f();
}

safe::generator<int> coro() {
  co_yield SE; // expected-error {{('StmtExpr')}}
}
