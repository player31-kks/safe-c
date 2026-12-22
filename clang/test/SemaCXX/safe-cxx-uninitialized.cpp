// Under -fsafe-cxx, reading a local before it is written is an error, as in
// Safe C, and -Wno-uninitialized cannot turn it off. An __unsafe function
// keeps the warning.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -Wno-uninitialized -verify %s
// Without -fsafe-cxx these are off-by-default warnings.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -D__unsafe= -verify=plain %s
// plain-no-diagnostics

int definite() {
  int x;    // expected-note {{initialize the variable 'x' to silence this warning}}
  return x; // expected-error {{variable 'x' is uninitialized when used here}}
}

void take(const int &);
void constRef() {
  int x;
  take(x); // expected-error {{variable 'x' is uninitialized when passed as a const reference argument here}}
}

int lambda() {
  auto l = [] {
    int x;    // expected-note {{initialize the variable 'x' to silence this warning}}
    return x; // expected-error {{variable 'x' is uninitialized when used here}}
  };
  return l();
}

template <class T> T inTemplate() {
  T x;      // expected-note {{initialize the variable 'x' to silence this warning}}
  return x; // expected-error {{variable 'x' is uninitialized when used here}}
}
int useTemplate() { return inTemplate<int>(); } // expected-note {{in instantiation of}}

__unsafe int vouched() {
  int x;    // expected-note {{initialize the variable 'x' to silence this warning}}
  return x; // expected-warning {{variable 'x' is uninitialized when used here}}
}

int fine() {
  int x;
  x = 1;
  return x;
}

// A use the analysis can't see through may read the variable.
void set(int &);
int outParam() {
  int x;  // expected-note {{initialize the variable 'x' to silence this warning}}
  set(x); // expected-error {{variable 'x' is uninitialized when used here}}
  return x;
}

int captured() {
  int x; // expected-note {{initialize the variable 'x' to silence this warning}}
  auto l = [&] { return x; }; // expected-error {{variable 'x' is uninitialized when used here}}
  x = 1;
  return l();
}

int capturedAfter() {
  int x;
  x = 1;
  auto l = [&] { return x; };
  set(x);
  return l();
}

void constRefOnOnePath(bool c) {
  int x;
  if (c)
    x = 1;
  take(x); // expected-error {{variable 'x' is uninitialized when passed as a const reference argument here}}
}
