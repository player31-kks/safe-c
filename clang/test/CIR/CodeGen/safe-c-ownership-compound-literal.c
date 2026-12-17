// A compound literal of a library struct is zero-filled through a 'void *',
// the same way '= {0}' fills a struct inside another; zeros are null
// pointers, so nothing is freed or kept.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety -fnullability-default=nonnull -triple arm64-apple-macosx13 \
// RUN: -mllvm -safe-c-ownership=true -mllvm -safe-c-redeclared=false -isystem %S/Inputs/safe-c-sys -verify %s
// expected-no-diagnostics
#include <zbox.h>

void reset(struct zbox *b) { *b = (struct zbox){0}; }
int fresh(void) {
  struct zbox b = (struct zbox){0};
  return b.a;
}
