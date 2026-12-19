// The rest of the kinds the census (clang/include/clang/Sema/SafeCXXKinds.def)
// marks Refused that C++ code can reach: GNU and Clang builtins, vector and
// matrix extensions, MS properties, #embed and C++26 expansion statements.
// Each must be refused by the census's own message. clang/utils/safe-cxx/kinds/
// check.ts fails when a Refused kind has no test like these (or a reason it
// cannot be written).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++2c -fsyntax-only -fsafe-cxx -fenable-matrix -fms-extensions -freflection -verify %t/use.cpp

//--- data.bin
ab
//--- use.cpp
struct P {
  int a = 0;
  int b = 0;
};
typedef int v4 __attribute__((ext_vector_type(4)));
typedef float v4f __attribute__((ext_vector_type(4)));
typedef int m2 __attribute__((matrix_type(2, 2)));

int indirect(int n) {
  void *t = &&out; // expected-error {{('AddrLabelExpr'); use a switch}}
  goto *t;         // expected-error {{('IndirectGotoStmt'); use a switch}}
out:               // expected-error {{('LabelStmt')}}
  return n;
}
int imag() { return __imag__(1i); } // expected-error {{('ImaginaryLiteral'); use std::complex}}
unsigned long off() { return __builtin_offsetof(P, b); } // expected-error {{('OffsetOfExpr'); name the member}}
unsigned long rank() { return __array_rank(int[2][3]); } // expected-error {{('ArrayTypeTraitExpr'); use std::rank or std::extent}}
bool exprTrait(int x) { return __is_lvalue_expr(x); } // expected-error {{('ExpressionTraitExpr')}}
int atomic(int &x) {
  return __atomic_load_n(&x, 5); // expected-error {{('AtomicExpr'); use std::atomic}} \
                                    expected-error {{taking the address of an object}} expected-note {{use a reference}}
}
int line() { return __builtin_LINE(); } // expected-error {{('SourceLocExpr')}}
void shuffle(v4 a) { (void)__builtin_shufflevector(a, a, 0, 1, 2, 3); } // expected-error {{('ShuffleVectorExpr')}}
void convert(v4 a) { (void)__builtin_convertvector(a, v4f); } // expected-error {{('ConvertVectorExpr')}}
int element(v4 a) { return a.x; } // expected-error {{('ExtVectorElementExpr')}}
int matrix(m2 m) { return m[0][1]; } // expected-error {{('MatrixSubscriptExpr')}}

// An array captured by copy is copied element by element.
int copyArray(const P &p) {
  P a[1] = {p};
  auto f = [a] { return 0; }; // expected-error {{('ArrayInitLoopExpr'); use std::array}} \
                                 expected-error {{'a' indexes a C array}} expected-note {{use std::array, std::vector or std::span}}
  // The index has no source location of its own.
  // expected-error@*:* {{('ArrayInitIndexExpr'); use std::array}}
  return f();
}

struct M {
  int get() const { return 1; }
  __declspec(property(get = get)) int prop;
};
int property(const M &m) { return m.prop; } // expected-error {{('PseudoObjectExpr')}} \
                                               expected-error {{('MSPropertyRefExpr')}}

struct Two {
  unsigned char a = 0, b = 0;
};
int embed() {
  Two d = {
#embed "data.bin" limit(2) // expected-error {{('EmbedExpr')}}
  };
  return d.a;
}

int expand() {
  int s = 0;
  template for (constexpr int i : {1, 2}) // expected-error {{('CXXExpansionStmtPattern'); use a loop or a fold over a parameter pack}}
    s += i;
  return s;
}

// A designator that overrides part of an earlier initializer exists only in
// the list's semantic form, which the walk does not visit on its own.
P makeP();
struct Q {
  P p;
  int c = 0;
};
Q override() {
  Q q = {.p = makeP(), .p.a = 1}; // expected-error {{('DesignatedInitUpdateExpr'); initialize each member once}} \
                                     expected-warning {{nested designators are a C99 extension}} \
                                     expected-warning {{initializer partially overrides prior initialization}} \
                                     expected-note {{previous initialization is here}}
  return q;
}

bool reflect() { return ^^int == ^^int; } // expected-error 2 {{('CXXReflectExpr')}}
