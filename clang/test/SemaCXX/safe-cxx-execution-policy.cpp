// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -verify -isystem %S/Inputs/safe-cxx-execution %s

// A parallel algorithm calls the lambda on several threads at once: k += x
// would race, and the thread rules never see those threads.

#include <execution>

int f() {
  int k = 0;
  std::for_each(std::execution::par, 0, 1, [&](int x) { k += x; }); // expected-error {{an execution policy is not allowed; a parallel algorithm runs the callable on several}}
  std::for_each(std::execution::seq, 0, 1, [&](int x) { k += x; }); // expected-error {{an execution policy is not allowed; a parallel algorithm runs the callable on several}}
  std::for_each(0, 1, [&](int x) { k += x; });
  return k;
}

// Safe C++ fix notes.
// expected-note@10 {{drop the policy}}
// expected-note@10 {{or use std::jthread with safe::synchronized<T> for the shared state}}
// expected-note@11 {{drop the policy}}
// expected-note@11 {{or use std::jthread with safe::synchronized<T> for the shared state}}
