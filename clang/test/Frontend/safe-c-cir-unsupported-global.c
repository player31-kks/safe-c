// A global initializer ClangIR could not build was an error, not a crash (it
// went on with no initializer). This one, a counted pointer to an array, now
// builds (safe-c-global-counted-init.c); no other known initializer reaches
// that error, so the test keeps the example accepted.
// expected-no-diagnostics
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN:   -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -include safec.h -verify %s
static const int g4[4] = {1, 2, 3, 4};
struct B { int n; const int *_Static __counted_by(n) p; };
static const struct B gb = {4, g4};
int main(void) { return gb.p[0]; }
