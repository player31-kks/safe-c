// -fsafe-c-bounds=proven makes every function __bounds_proven, except one
// marked __bounds_unproven. The default (runtime) and -fsafe-c-bounds=runtime
// leave every unmarked function with run-time checks.
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -isystem %S/Inputs \
// RUN:   -fsafe-c-bounds=proven -verify=proven %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -isystem %S/Inputs \
// RUN:   -fsafe-c-bounds=runtime -verify=runtime %s
// RUN: %clang_cc1 -fsyntax-only -fsafe-c -fbounds-safety -fnullability-safety \
// RUN:   -fnullability-default=nonnull -include safec.h -isystem %S/Inputs \
// RUN:   -verify=runtime %s
// RUN: not %clang_cc1 -fsyntax-only -fsafe-c -fsafe-c-bounds=sometimes %s 2>&1 \
// RUN:   | FileCheck %s --check-prefix=BAD
// BAD: invalid value 'sometimes' in '-fsafe-c-bounds=sometimes'

typedef __SIZE_TYPE__ size_t;

int unmarked(const int *__counted_by(n) a, size_t n, size_t i) {
  return a[i]; // proven-error {{Safe C cannot prove 'i < n' for 'a[i]'}} \
                  proven-note {{have every caller prove it with '_Pre(i < n)'}}
}

int checked(const int *__counted_by(n) a, size_t n, size_t i) {
  if (i >= n)
    return 0;
  return a[i];
}

__bounds_unproven int opted_out(const int *__counted_by(n) a, size_t n, size_t i) {
  return a[i];
}

__bounds_proven int marked(const int *__counted_by(n) a, size_t n, size_t i) {
  return a[i]; // proven-error {{Safe C cannot prove 'i < n' for 'a[i]'}} \
                  proven-note {{have every caller prove it with '_Pre(i < n)'}} \
                  runtime-error {{Safe C cannot prove 'i < n' for 'a[i]'}} \
                  runtime-note {{have every caller prove it with '_Pre(i < n)'}}
}
