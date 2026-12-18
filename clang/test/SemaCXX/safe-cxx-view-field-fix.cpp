// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -verify %s

// A class that stores a borrow is told how to keep it, not only to drop it.
// (A reference or view field makes the class a view class without the mark,
// so the field here is a raw pointer.)

struct Cursor {
  const int *p = nullptr; // expected-error {{field 'p' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
};

// Safe C++ fix notes.
// expected-note@8 {{keep the borrow as a reference: declare 'p' as [[clang::lifetime(src)]] const int &, mark}}
// expected-note@8 {{or store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@8 {{or store an index into the container it points into}}
