// A result cast to void is thrown away as one left as a statement: insert's
// pair<iterator, bool> dies at the semicolon either way. Keeping it is still
// refused.

// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %S/Inputs/safe-cxx-set -verify %s

#include <set>

void discard(std::set<int> &s) {
  s.insert(1);
  (void)s.insert(2);
  static_cast<void>(s.insert(3));
  (void)(s.insert(4));
  void(s.insert(5));
}
bool second(std::set<int> &s) { return s.insert(6).second; }

bool kept(std::set<int> &s) {
  auto [it, inserted] = s.insert(7); // expected-error {{'' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}} expected-error {{a temporary of a class that holds a borrow is not allowed in Safe C++}}
  return inserted;
}
bool keptCast(std::set<int> &s) {
  auto r = (s.insert(8)); // expected-error {{'r' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}} expected-error {{a temporary of a class that holds a borrow}}
  (void)r;
  return true;
}

// Safe C++ fix notes.
// expected-note@19 {{keep only the bool: write 'bool inserted = s.insert(7).second;' instead, and look the}}
// expected-note@23 {{keep only the bool: write 'bool inserted = s.insert(8).second;' instead, and look the}}
// expected-note@19 {{use your own class with [[clang::lifetime_params(a)]]}}
// expected-note@23 {{use your own class with [[clang::lifetime_params(a)]]}}
