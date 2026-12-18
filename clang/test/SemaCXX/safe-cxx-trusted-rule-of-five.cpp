// An __unsafe class with a raw pointer field and its own destructor must
// declare its copy constructor, copy assignment, move constructor and move
// assignment (written, = default or = delete): a copy or move the compiler
// writes copies the pointer, and both destructors then free it.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -verify %s

class __unsafe NoneDeclared { // expected-error {{'NoneDeclared' has a raw pointer field and its own destructor but no copy constructor,}}
  int *d;
public:
  __unsafe NoneDeclared() : d(new int(7)) {}
  __unsafe ~NoneDeclared() { delete d; }
};

class __unsafe CopyOnly { // expected-error {{'CopyOnly' has a raw pointer field and its own destructor but no move constructor, move}}
  int *d;
public:
  __unsafe CopyOnly() : d(new int(7)) {}
  __unsafe CopyOnly(const CopyOnly &o) : d(new int(*o.d)) {}
  __unsafe CopyOnly &operator=(const CopyOnly &o) { *d = *o.d; return *this; }
  __unsafe ~CopyOnly() { delete d; }
};

class __unsafe AllFour {
  int *d;
public:
  __unsafe AllFour() : d(new int(7)) {}
  __unsafe AllFour(const AllFour &o) : d(new int(*o.d)) {}
  __unsafe AllFour &operator=(const AllFour &o) { *d = *o.d; return *this; }
  AllFour(AllFour &&) = delete;
  AllFour &operator=(AllFour &&) = delete;
  __unsafe ~AllFour() { delete d; }
};

// A pointer that does not own: = default says the compiler's copy is right.
class __unsafe Borrowing {
  int *s;
public:
  __unsafe explicit Borrowing(int &x) : s(&x) {}
  Borrowing(const Borrowing &) = default;
  Borrowing &operator=(const Borrowing &) = default;
  Borrowing(Borrowing &&) = default;
  Borrowing &operator=(Borrowing &&) = default;
  __unsafe ~Borrowing() { ++*s; }
};

// No destructor of its own: nothing frees the pointer twice.
class __unsafe NoDtor {
  const int *p = nullptr;
public:
  __unsafe void set(const int &x) { p = &x; }
};

// A template is checked when it is instantiated.
template <class T> class __unsafe Holder { // expected-error {{'Holder' has a raw pointer field and its own destructor but no copy constructor, copy}}
  T *p;
public:
  __unsafe Holder() : p(new T()) {}
  __unsafe ~Holder() { delete p; }
};
void use() { Holder<int> h; (void)h; } // expected-note {{in instantiation of template class}}

// Safe C++ fix notes.
// expected-note@7 {{write each of them}}
// expected-note@7 {{or = delete them}}
// expected-note@7 {{or = default them, if the pointer does not own what it points to}}
// expected-note@14 {{write each of them}}
// expected-note@14 {{or = delete them}}
// expected-note@14 {{or = default them, if the pointer does not own what it points to}}
// expected-note@54 {{write each of them}}
// expected-note@54 {{or = delete them}}
// expected-note@54 {{or = default them, if the pointer does not own what it points to}}
