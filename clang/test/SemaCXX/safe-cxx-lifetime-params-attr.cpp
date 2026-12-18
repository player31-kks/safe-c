// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify=both %s
// RUN: %clang_cc1 -std=c++20 -fsafe-cxx -fsyntax-only -verify=both,safe %s

// The names in lifetime_params, lifetime and lifetimes are checked in any
// mode; Safe C++ also requires every borrowing field to name its parameter.

struct [[clang::lifetime_params(a, b)]] Two {
  [[clang::lifetime(a)]] const int &x;
  [[clang::lifetime(b)]] const int *y = nullptr;
  [[clang::lifetime(c)]] const int *z = nullptr; // both-error {{'c' is not a lifetime parameter of 'Two'}} safe-error {{without [[clang::lifetime(p)]]}}
  const int *w = nullptr; // safe-error {{a field holding a reference, pointer, view or iterator without [[clang::lifetime(p)]] in}}
  int n = 0;
  [[clang::lifetimes(a = p, b = q)]] Two(const int &p, const int *q) : x(p), y(q) {}
  [[clang::lifetimes(return = a)]] const int &first() const { return x; }
  [[clang::lifetimes(return = this)]] const int &self() const { return n; }
  [[clang::lifetimes(return = c)]] const int &bad() const; // both-error {{'c' in 'lifetimes' is not a parameter of 'bad', 'this', or a lifetime parameter of its class}}
};

struct [[clang::lifetime_params(a, a)]] Dup { // both-error {{duplicate lifetime parameter 'a'}}
};

struct Plain {
  [[clang::lifetime(a)]] int *p = nullptr; // both-error {{'lifetime' on a field of 'Plain', which has no 'lifetime_params'}} safe-error {{field 'p' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
};

[[clang::lifetimes(a = x, b = y)]] Two make(const int &x, const int *y);
[[clang::lifetimes(c = x)]] Two make2(const int &x); // both-error {{'c' is not a lifetime parameter of 'Two'}}
[[clang::lifetimes(a = x, a = x)]] Two make3(const int &x); // both-error {{'a' is bound twice in 'lifetimes'}}
[[clang::lifetimes(a = z)]] Two make4(const int &x); // both-error {{'z' in 'lifetimes' is not a parameter of 'make4'}}
[[clang::lifetimes(a = n)]] Two make5(int n); // both-error {{'n' in 'lifetimes' cannot hold a borrow; bind a reference, pointer, view or iterator parameter}}
[[clang::lifetimes(return = x)]] const int &pick(const int &x, const int &y);
[[clang::lifetimes(a = x)]] const int &pick2(const int &x); // both-error {{'a' is not a lifetime parameter of the result; only 'return' can be bound here}}
[[clang::lifetimes(return = this)]] const int &free_fn(const int &x); // both-error {{'this' in 'lifetimes' is not a parameter of 'free_fn'}}
[[clang::lifetimes(return x)]] const int &pick3(const int &x); // both-error {{expected 'name = parameter' in 'lifetimes'}}

struct [[clang::lifetime_params(a)]] Amb {
  [[clang::lifetime(a)]] const int &r;
  explicit Amb(const int &v) : r(v) {}
  [[clang::lifetimes(return = a)]] const int &get(const int &a) const; // both-error {{'a' in 'lifetimes' names both a parameter and a lifetime parameter of the class; rename the parameter}}
};

struct [[clang::lifetime_params(a)]] Ctor {
  [[clang::lifetime(a)]] const int &r;
  [[clang::lifetimes(return = v)]] explicit Ctor(const int &v) : r(v) {} // both-error {{'return' cannot be bound in a constructor's 'lifetimes'; bind the class's lifetime parameters}}
};

// Safe C++ fix notes.
// safe-note@23 {{keep the borrow as a reference: declare 'p' as [[clang::lifetime(src)]] int &, mark}}
// safe-note@23 {{or store an owning type: std::string, std::vector, std::unique_ptr}}
// safe-note@23 {{or store an index into the container it points into}}

// Safe C++ fix notes.
// safe-note@10 {{name its lifetime parameter, as in [[clang::lifetime(a)]]}}
// safe-note@11 {{name its lifetime parameter, as in [[clang::lifetime(a)]]}}
