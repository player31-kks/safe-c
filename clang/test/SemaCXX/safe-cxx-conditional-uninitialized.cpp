// Under -fsafe-cxx, a local that may not be written before it is read is an
// error. The ports (json11, argparse, yaml-cpp, LevelDB) had none.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -verify %s
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify=plain %s
// plain-no-diagnostics

int maybe(bool c) {
  int x;    // expected-note {{initialize the variable 'x' to silence this warning}}
  for (int i = 0; i < 2; ++i)
    if (c)
      x = i;
  return x; // expected-error {{variable 'x' may be uninitialized when used here}}
}
