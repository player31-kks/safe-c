// Issue 351: a library's own API notes give its owner's methods the same
// SafeCXXEffect notes as safecxx-std.apinotes gives the std containers, with
// the same fail-closed default: a non-const method with no note ends every
// borrow into the object, and the error says no notes describe it.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/notes -verify=expected,notes %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -isystem %t/bare -verify=expected,bare %t/use.cpp

//--- notes/lib.h
#pragma once
namespace lib {
class Vec {
public:
  int &get(unsigned i) { return d_[i % 4]; }
  const int &get(unsigned i) const { return d_[i % 4]; }
  void touch() { ++n_; }
  void grow() { ++n_; }
  int *begin() { return d_; }
private:
  int d_[4] = {};
  unsigned n_ = 0;
};
}

//--- notes/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: Vec
        SafeCXXKind: owner
        Methods:
          - Name: touch
            SafeCXXEffect: reads
          - Name: grow
            SafeCXXEffect: invalidates
          - Name: begin
            SafeCXXEffect: reads

//--- bare/lib.h
#pragma once
namespace lib {
class Vec {
public:
  int &get(unsigned i) { return d_[i % 4]; }
  const int &get(unsigned i) const { return d_[i % 4]; }
  void touch() { ++n_; }
  void grow() { ++n_; }
  int *begin() { return d_; }
private:
  int d_[4] = {};
  unsigned n_ = 0;
};
}

//--- bare/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: Vec
        SafeCXXKind: owner

//--- use.cpp
#include <lib.h>

// 'touch' is noted 'reads': a borrow of an element survives it. With no note
// it gets the worst case, and the error says so.
int touched(lib::Vec &v) { // bare-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  int &r = v.get(0);
  v.touch(); // bare-note {{no notes for 'lib::Vec::touch', so the checker assumes it may move or free what 'v' holds; describe it in API notes}}
  return r; // bare-note {{'r' is used here}}
}

// 'grow' is noted 'invalidates': refused either way, and only the unnoted
// one says it has no notes.
int grown(lib::Vec &v) { // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  int &r = v.get(0);
  v.grow(); // notes-note {{this call may move or free what 'v' holds}} bare-note {{no notes for 'lib::Vec::grow'}}
  return r; // expected-note {{'r' is used here}}
}

// A raw pointer iterator stays refused, noted or not: nothing checks its bounds.
int first(lib::Vec &v) {
  int *it = v.begin(); // expected-error {{a raw pointer from a [[gsl::Owner]] class's method is not allowed}} expected-note {{use a range-for loop}}
  return *it;
}
