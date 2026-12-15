// std::function's operator() is const, so a call through a const reference
// to it looks like a read. If the stored callable can change itself on that
// call (a mutable lambda, a functor with a non-const operator(), a held
// object writable through const), it can reach itself again through a const
// path (a const self parameter, a shared_ptr<const T>, a const method, a
// destructor) and free state that a borrow in its own outer call points into.
// As with Rust's Fn, only a callable whose const call changes nothing may go
// in. The rule is computed from the target's type: its call operators and
// what it holds.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/Inputs/safe-cxx-smart-ptr -verify %t/use.cpp

//--- sys/functional
#pragma clang system_header
namespace std {
template <class> class function;
template <class R, class... A> class function<R(A...)> {
public:
  function() noexcept;
  template <class F> function(F f);
  function(const function &);
  ~function();
  template <class F> function &operator=(F f);
  function &operator=(const function &);
  R operator()(A... a) const;
};
template <class T> class deque {
  T *p_ = nullptr;
  unsigned n_ = 0;

public:
  deque();
  deque(unsigned, const T &);
  deque(const deque &);
  ~deque();
  T &operator[](unsigned);
  const T &operator[](unsigned) const;
  void assign(unsigned, const T &);
};
} // namespace std

//--- use.cpp
#include <functional>
#include <memory>

struct Self {
  std::function<int(const Self &, int)> f;
};

// A mutable lambda: its call operator is not const.
void mutable_lambda() {
  Self s{[v = std::deque<int>(4, 1)](const Self &self, int depth) mutable -> int { // expected-error {{a std::function target that can change its own state when called through const is not allowed in Safe C++; make the lambda non-mutable and capture by value or const reference, or pass the callable as a template parameter}}
    if (depth > 0) {
      v.assign(1000, 2);
      return 0;
    }
    int &r = v[0];
    self.f(self, 1);
    r = 5;
    return r;
  }};
  (void)s;
}

// A functor class with a non-const operator().
struct Grow {
  std::deque<int> v;
  int operator()(const Self &self, int depth);
};
void functor() {
  Self s{Grow()}; // expected-error {{a std::function target that can change its own state when called through const}}
  (void)s;
}

// Assignment is a way in too.
void assigned() {
  Self s;
  s.f = Grow(); // expected-error {{a std::function target that can change its own state when called through const}}
}

// A const operator(), but a field reachable as writable through const: a
// const shared_ptr<T> still hands out T&.
struct SharedGrow {
  std::shared_ptr<std::deque<int>> v = std::make_shared<std::deque<int>>();
  int operator()(const Self &, int) const;
};
void shared_field() {
  Self s{SharedGrow()}; // expected-error {{a std::function target that can change its own state when called through const}}
  (void)s;
}

// shared_ptr<const T> where T holds the function: the const object still
// runs a mutable target.
struct Node {
  std::function<int(int)> f;
};
void shared_const_node() {
  auto sp = std::make_shared<const Node>(Node{[n = std::deque<int>(4, 1)](int d) mutable { // expected-error {{a std::function target that can change its own state when called through const}}
    n.assign(d, 0);
    return d;
  }});
  (void)sp;
}

// Safe neighbours: a non-mutable lambda that captures by value, a functor
// with a const operator() over owned data, a function pointer, a copy of
// another std::function, a shared object that is const.
int plain(const Self &, int d) { return d; }
struct Look {
  std::deque<int> v;
  int operator()(const Self &, int d) const { return d; }
};
void fine() {
  Self a{[v = std::deque<int>(4, 1)](const Self &, int d) { return v[0] + d; }};
  Self b{Look()};
  Self c{plain};
  Self d{a.f};
  auto cv = std::make_shared<const std::deque<int>>();
  Self e{[cv](const Self &, int d) { return (*cv)[0] + d; }};
  b.f = Look();
  (void)c;
  (void)d;
  (void)e;
}
