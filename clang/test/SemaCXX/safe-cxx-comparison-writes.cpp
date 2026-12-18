// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -verify %s

// The library compares an object with itself, so a comparison operator may not
// be able to write through either side.

using nullptr_t = decltype(nullptr);

struct A {
  int v = 0;
  bool operator==(const A &o) const { return v == o.v; }
  bool operator<(const A &o) const { return v < o.v; }
  // std::nullptr_t points at nothing: nothing can be written through it.
  bool operator==(nullptr_t) const { return v == 0; }
  bool operator!=(nullptr_t) const { return v != 0; }
};

struct B {
  int v = 0;
  bool operator==(const B &o) { return v == o.v; } // expected-error {{a comparison operator that can write is not allowed; the library compares an object with}}
  bool operator<(B &o) const { return v < o.v; } // expected-error {{a comparison operator that can write is not allowed; the library compares an object with}}
};

struct C {
  int v = 0;
};
bool operator==(C &a, const C &b) { return a.v == b.v; } // expected-error {{a comparison operator that can write is not allowed; the library compares an object with}}
bool operator<(const C &a, const C &b) { return a.v < b.v; }
bool operator==(const C &a, nullptr_t) { return a.v == 0; }

bool use(const A &a, const C &c) {
  return a == nullptr || !(a != nullptr) || a == a || a < a || c < c ||
         c == nullptr;
}

// Safe C++ fix notes.
// expected-note@19 {{make it const and take const references}}
// expected-note@20 {{make it const and take const references}}
// expected-note@26 {{make it const and take const references}}
