// A [[gsl::Owner]] class from a system header may keep its representation in
// a private base (or a protected base of a final class), as it may in a private
// field: a checked struct can hold it. A public base, a protected base of a
// class checked code can derive from, and a friend outside the class that
// reaches the base stay refused, since each lets checked code rebind the
// owner's pointer. Reported in issue #79.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp

//--- sys/my_string.h
#pragma once
struct [[gsl::Pointer]] RawView {
  const char *data = nullptr;
  unsigned long size = 0;
};
class [[gsl::Owner(char)]] OwnedByField {
  RawView view_;
public:
  OwnedByField() = default;
};
class [[gsl::Owner(char)]] OwnedByPrivateBase : private RawView {
  friend void outsideFriend(OwnedByPrivateBase &);
  friend void outsideFriendCast(OwnedByPrivateBase &);
public:
  OwnedByPrivateBase() = default;
  unsigned long length() const { return size; }
};
class [[gsl::Owner(char)]] OwnedByProtectedFinal final : protected RawView {
public:
  OwnedByProtectedFinal() = default;
};
class [[gsl::Owner(char)]] OwnedByProtectedBase : protected RawView {
public:
  OwnedByProtectedBase() = default;
};
class [[gsl::Owner(char)]] OwnedByPublicBase : public RawView {
public:
  OwnedByPublicBase() = default;
};
class BadSub : public OwnedByField {
  const int *raw_ = nullptr;
};

//--- use.cpp
#include <my_string.h>

struct H1 { OwnedByField s; };
struct H2 { OwnedByPrivateBase s; };
struct H3 { OwnedByProtectedFinal s; };
struct H4 { OwnedByProtectedBase s; }; // expected-error {{field 's' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
struct H5 { OwnedByPublicBase s; };    // expected-error {{field 's' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
struct H6 { BadSub s; };               // expected-error {{field 's' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}

unsigned long len(const OwnedByPrivateBase &s) { return s.length(); }

// A friend defined in checked code is not the class's own code.
void outsideFriend(OwnedByPrivateBase &s) {
  s.size = 0; // expected-error {{converting a [[gsl::Owner]] class to its private base is not allowed; the base's fields}}
}
void outsideFriendCast(OwnedByPrivateBase &s) {
  // expected-error@+2 {{a non-const reference to a reference, pointer, view or iterator is not allowed; a write}}
  // expected-error@+1 {{converting a [[gsl::Owner]] class to its private base is not allowed; the base's fields}}
  RawView &r = s;
  (void)r;
}

// Safe C++ fix notes.
// expected-note@6 {{store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@6 {{or store an index into the container it points into}}
// expected-note@7 {{store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@7 {{or store an index into the container it points into}}
// expected-note@8 {{store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@8 {{or store an index into the container it points into}}

// Safe C++ fix notes.
// expected-note@14 {{add a method to the class}}
// expected-note@19 {{use the variable itself}}
// expected-note@19 {{add a method to the class}}
