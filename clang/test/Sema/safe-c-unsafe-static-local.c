// '__unsafe' on a static local is what the race error asks for, so it is not
// reported as unneeded.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -Wunused-unsafe -verify %s
struct rs { int a; };
int needed(void) { __unsafe static struct rs r = { 1 }; return r.a; }
int missing(void) { static struct rs r = { 1 }; return r.a; } // expected-error {{'r' can be changed by any thread}}
