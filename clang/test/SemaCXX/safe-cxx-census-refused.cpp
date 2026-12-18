// Kinds the census (clang/include/clang/Sema/SafeCXXKinds.def) marks refused, each
// spelled so that it carries a borrow the borrow checker would not follow. The
// switch Sema uses is that table, so a kind is refused here because
// the census says so, not because a rule names its spelling.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++2c -fsyntax-only -fsafe-cxx -fblocks -isystem %t/sys -isystem %S/Inputs/safe-cxx-string-view -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fopenmp -verify %t/omp.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -x objective-c++ -verify %t/objc.mm

//--- sys/typeinfo
#pragma clang system_header
#define _LIBCPP_VERSION 1
namespace std {
class type_info {
public:
  virtual ~type_info();
  bool operator==(const type_info &) const noexcept;
};
} // namespace std

//--- use.cpp
#include <typeinfo>
#include <string_view>

// If-borrow kinds: accepted only as a prvalue whose type cannot hold a borrow.
struct Plain {
  int a = 0, b = 0;
};
struct HoldsView {
  std::string_view s; // expected-note {{view class because field}}
  int n = 0;
};
int parenAggregate(std::string_view v) {
  Plain p(1, 2);
  HoldsView h(v, 1); // expected-error {{this kind of expression is not checked by Safe C++ ('CXXParenListInitExpr'); give the class a constructor taking what it borrows}} \
                        expected-error {{building a view class without its constructor}}
  return p.a + h.n;
}

int stmtExpr(int x) {
  return ({ x; }); // expected-error {{this kind of expression is not checked by Safe C++ ('StmtExpr'); use a lambda called in place}}
}

int &binaryConditional(int &a [[clang::lifetimebound]],
                       int &b [[clang::lifetimebound]]) {
  return a ?: b; // expected-error {{this kind of expression is not checked by Safe C++ ('BinaryConditionalOperator'); write a ? a : b}}
}

int &choose(int &a [[clang::lifetimebound]], int &b [[clang::lifetimebound]]) {
  return __builtin_choose_expr(1, a, b); // expected-error {{this kind of expression is not checked by Safe C++ ('ChooseExpr'); use if constexpr}}
}

int &generic(int &a [[clang::lifetimebound]]) {
  return _Generic(a, int: a); // expected-error {{this kind of expression is not checked by Safe C++ ('GenericSelectionExpr'); use overloads or if constexpr}}
}

template <class... T> int &first(T &...a [[clang::lifetimebound]]) {
  return a...[0]; // expected-error {{this kind of expression is not checked by Safe C++ ('PackIndexingExpr'); use std::get on a tuple}}
}
int usePackIndex() {
  int x = 1, y = 2;
  return first(x, y); // expected-note {{in instantiation of function template specialization}}
}

bool sameType(int a) {
  return typeid(a) == typeid(int); // expected-error 2 {{this kind of expression is not checked by Safe C++ ('CXXTypeidExpr'); use a virtual function}}
}

int compoundLiteral() {
  return (int){1}; // expected-error {{this kind of expression is not checked by Safe C++ ('CompoundLiteralExpr'); use a braced temporary, T{...}}}
}

int block() {
  auto b = ^{ return 1; }; // expected-error {{this kind of expression is not checked by Safe C++ ('BlockExpr'); use a lambda}}
  return 0;
}

int jump(int n) {
  if (n)
    goto out; // expected-error {{this kind of statement is not checked by Safe C++ ('GotoStmt'); use a loop with break or continue, or return}}
  return 1;
out: // expected-error {{this kind of statement is not checked by Safe C++ ('LabelStmt'); use a loop with break or continue, or return}}
  return 0;
}

// Safe C++ fix notes.
// expected-note@14 {{give the class a constructor taking what it borrows}}

//--- omp.cpp
// OpenMP is another language's kind: refused if -fsafe-cxx ever reaches one.
int sum(int n) {
  int s = 0;
#pragma omp parallel for reduction(+ : s) // expected-error {{this kind of statement is not checked by Safe C++ ('OMPParallelForDirective'); move it into an unchecked function}}
  // expected-error@+1 {{this kind of statement is not checked by Safe C++ ('CapturedStmt')}}
  for (int i = 0; i < n; ++i)
    s += i;
  return s;
}

//--- objc.mm
// So is Objective-C++.
@interface X
- (int)f;
@end
int g(X *x) {
  return [x f]; // expected-error {{this kind of expression is not checked by Safe C++ ('ObjCMessageExpr'); move it into an unchecked function}}
}
