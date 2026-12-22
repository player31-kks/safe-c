// '__unsafe' on a static local that never changes is reported as unneeded.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -Wunused-unsafe -verify %s
int constant(void) { __unsafe static const int c = 1; return c; } // expected-warning {{unsafe block contains nothing Safe C would reject}}
