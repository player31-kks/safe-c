// RUN: %clang_cc1 -fsafe-cxx -std=c++20 -fsyntax-only -verify %s

// The make-const note analyzes the callee's body during Sema. A second note,
// for a function parsed after the first, used to hit an assertion because the
// AST parent map had been built before that function existed.

void g1(int &a, int &b) { (void)(a + b); } // expected-note {{make 'a' and 'b' const: void g1(const int &a, const int &b)}}
void u1(int &x) { g1(x, x); } // expected-error {{overlaps another argument}} expected-note {{pass the object once}} expected-note {{or copy}}
void g2(int &a, int &b) { (void)(a + b); } // expected-note {{make 'a' and 'b' const: void g2(const int &a, const int &b)}}
void u2(int &x) { g2(x, x); } // expected-error {{overlaps another argument}} expected-note {{pass the object once}} expected-note {{or copy}}
