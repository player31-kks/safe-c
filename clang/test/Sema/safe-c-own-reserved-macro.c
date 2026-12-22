// A program may redefine a '__X' macro of its own, as kernel headers do, but not
// one that the compiler or safec.h defines.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -include safec.h -I %t -verify -verify-ignore-unexpected=note %t/main.c
//--- own.h
#define __OWN 1
#define __OTHER 1
//--- main.c
#include "own.h"
#undef __OWN
#define __OWN 2
#undef __OTHER
#undef __counted_by // expected-error {{'__counted_by'}}
#undef __SAFE_C__ // expected-error {{'__SAFE_C__'}}
int two(void) { return __OWN; }
