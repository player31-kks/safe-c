// Kinds the census (clang/include/clang/Sema/SafeCXXKinds.def) marks modeled that
// can hold a borrow, where no other test covers them: a good and a bad use each.
//
// CXXRewrittenBinaryOperator: a < b written for operator<=> is (a <=> b) < 0.
// The CFG visits that rewritten form on its own, but the node's value did not
// carry the form's borrows, so a reference that the spelled-out form is refused
// for was accepted when written as a < b (a use after free under ASan).
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -verify %s

struct A {
  int v = 0;
};
struct Cmp {
  const A &a;
  Cmp(const A &a [[clang::lifetimebound]]) : a(a) {}
};
Cmp operator<=>(const A &x [[clang::lifetimebound]], const A &);
const A &operator<(Cmp c, int);

const A &spelledOut(const A &a) {
  A t;
  return (t <=> a) < 0; // expected-error {{stack memory associated with local variable 't' is returned}} \
                           expected-note {{returned here}}
}

const A &rewritten(const A &a) {
  A t;
  return t < a; // expected-error {{stack memory associated with local variable 't' is returned}} \
                   expected-note {{returned here}}
}

bool rewrittenGood(const A &a, const A &b) {
  const A &r = a < b;
  return r.v == 0;
}
