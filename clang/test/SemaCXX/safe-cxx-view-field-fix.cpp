// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -verify %s

// A class that stores a borrow is told how to keep it, not only to drop it.
// (A reference or view field makes the class a view class without the mark,
// so the field here is a raw pointer.)

struct Cursor {
  const int *p = nullptr; // expected-error {{a field holding a raw pointer, reference or view is not allowed in Safe C++; store an owning type (std::string, std::vector, std::unique_ptr, std::shared_ptr) or an index, or to keep the borrow, mark the class [[gsl::Pointer]] ([[clang::lifetime_params]] for several borrows) and give it a constructor taking what it borrows}}
};
