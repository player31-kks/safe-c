// Calling a library callable object (std::function, a std::bind result,
// std::move_only_function, a std::not_fn result) ties the result to the object
// called, as any member function's result borrows `this`, and to the
// arguments. These wrappers own what they hold (captures, bound arguments), so
// the result may point into them. std::bind, std::bind_front and
// std::bind_back are refused outright (a lambda says the same with captures
// the checker follows); the bind holes below also keep the lifetime error the
// general rule gives, so either check alone refuses them.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++23 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/Inputs/safe-cxx-string-view -verify %t/use.cpp

//--- sys/functional
#pragma clang system_header
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };
template <class T>
constexpr typename remove_reference<T>::type &&move(T &&t) noexcept {
  return static_cast<typename remove_reference<T>::type &&>(t);
}

template <class> class function;
template <class R, class... A> class function<R(A...)> {
  // The stored target: a real std::function is never an empty class.
  void *buf_[4];

public:
  function() noexcept;
  template <class F> function(F f);
  function(const function &);
  function(function &&) noexcept;
  ~function();
  R operator()(A... a) const;
};

template <class> class move_only_function;
template <class R, class... A> class move_only_function<R(A...)> {
  void *buf_[4];

public:
  move_only_function() noexcept;
  template <class F> move_only_function(F f);
  move_only_function(move_only_function &&) noexcept;
  ~move_only_function();
  R operator()(A... a);
};

template <class F, class B> class __bind {
  F f_;
  B b_;

public:
  __bind(F f, B b);
  auto operator()() -> decltype(f_(b_));
};
template <class F, class B> __bind<F, B> bind(F f, B b);
template <class F, class B> __bind<F, B> bind_front(F f, B b);
template <class F, class B> __bind<F, B> bind_back(F f, B b);

template <class F> class __not_fn {
  F f_;

public:
  explicit __not_fn(F f);
  auto operator()() const -> decltype(!f_());
};
template <class F> __not_fn<F> not_fn(F f);
} // namespace std

//--- use.cpp
#include <functional>
#include <string_view>

struct Box {
  int v = 7;
};

// A value whose `!` hands back itself, so not_fn's result is a reference.
struct Neg {
  int v = 1;
  const Neg &operator!() const { return *this; }
};

// The holes: each result points into the callable object, which dies first.
// The lifetime error is on the declaration, with notes where the temporary
// ends and where the result is used.

int function_temporary() {
  std::string_view sv = std::function<std::string_view()>( // #f1
      [s = std::string("x")]() -> std::string_view { return s; })(); // #f1end
  return sv.size(); // #f1use
}
// expected-error@#f1 {{temporary object does not live long enough}}
// expected-error@#f1 {{std::function returning a reference, pointer or view is not allowed in Safe C++}}
// expected-warning@#f1 {{will be destroyed at the end of the full-expression}}
// expected-note@#f1end {{temporary object is destroyed here}}
// expected-note@#f1use {{later used here}}

int function_brace_temporary() {
  std::string_view sv = std::function<std::string_view()>{ // #f2
      [s = std::string("x")]() -> std::string_view { return s; }}(); // #f2end
  return sv.size(); // #f2use
}
// expected-error@#f2 {{temporary object does not live long enough}}
// expected-error@#f2 {{std::function returning a reference, pointer or view is not allowed in Safe C++}}
// expected-warning@#f2 {{will be destroyed at the end of the full-expression}}
// expected-note@#f2end {{temporary object is destroyed here}}
// expected-note@#f2use {{later used here}}

int bind_named_moved() {
  auto b = std::bind([](const std::string &s) -> std::string_view { return s; }, // expected-error {{std::bind is not allowed in Safe C++; use a lambda instead}}
                     std::string("x"));
  std::string_view sv = b(); // expected-error {{'sv' points into 'b', which a later call may move or free before 'sv' is used}}
  { auto dead = std::move(b); } // expected-note {{this call may move or free what 'b' holds}}
  return sv.size(); // expected-note {{is used here}}
}

int bind_temporary() {
  std::string_view sv = std::bind( // #b1
      [](const std::string &s) -> std::string_view { return s; },
      std::string("x"))(); // #b1end
  return sv.size(); // #b1use
}
// expected-error@#b1 {{temporary object does not live long enough}}
// expected-error@#b1 {{std::bind is not allowed in Safe C++; use a lambda instead}}
// expected-warning@#b1 {{will be destroyed at the end of the full-expression}}
// expected-note@#b1end {{temporary object is destroyed here}}
// expected-note@#b1use {{later used here}}

int bind_reference_moved() {
  auto b = std::bind([](Box &x) -> int & { return x.v; }, Box{}); // expected-error {{std::bind is not allowed in Safe C++; use a lambda instead}}
  int &r = b(); // expected-error {{'r' points into 'b', which a later call may move or free before 'r' is used}}
  { auto dead = std::move(b); } // expected-note {{this call may move or free what 'b' holds}}
  return r; // expected-note {{is used here}}
}

// std::move_only_function and std::not_fn are off the library list as well;
// the lifetime error is the one this file is about.
int move_only_function_temporary() {
  std::string_view sv = std::move_only_function<std::string_view()>( // #m1
      [s = std::string("x")]() -> std::string_view { return s; })(); // #m1end
  return sv.size(); // #m1use
}
// expected-error@#m1 {{temporary object does not live long enough}}
// expected-error@#m1 {{'move_only_function' is not on the Safe C++ library list}}
// expected-error@#m1 {{a temporary of a class that holds a borrow is not allowed in Safe C++}}
// expected-warning@#m1 {{will be destroyed at the end of the full-expression}}
// expected-note@#m1end {{temporary object is destroyed here}}
// expected-note@#m1use {{later used here}}

int not_fn_temporary() {
  const Neg &r = std::not_fn([n = Neg{}]() -> const Neg & { return n; })(); // #n1
  return r.v; // #n1use
}
// expected-error@#n1 {{temporary object does not live long enough}}
// expected-error@#n1 {{'not_fn' is not on the Safe C++ library list}}
// expected-error@#n1 {{a temporary of a class that holds a borrow is not allowed in Safe C++}}
// expected-warning@#n1 {{will be destroyed at the end of the full-expression}}
// expected-note@#n1 {{temporary object is destroyed here}}
// expected-note@#n1use {{later used here}}

// A wrapper held in a struct: the result borrows the struct, so moving the
// struct away ends it.
struct Holder {
  std::move_only_function<std::string_view()> f; // expected-error {{'std::move_only_function' is not on the Safe C++ library list; the checker does not know}} expected-error {{field 'f' borrows memory the struct doesn't own; Safe C++ needs to know how long it lives}}
};

int member_after_move() {
  // expected-error@+3 {{'h' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}}
  // expected-error@+2 2 {{a temporary of a class that holds a borrow is not allowed in Safe C++}}
  // expected-error@+1 {{'move_only_function' is not on the Safe C++ library list; the checker does not know what}}
  Holder h{[s = std::string("x")]() -> std::string_view { return s; }};
  std::string_view sv = h.f(); // expected-error {{'sv' points into 'h', which a later call may move or free before 'sv' is used}}
  { Holder dead = std::move(h); } // expected-error {{'dead' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow}} expected-note {{this call may move or free what 'h' holds}}
  return sv.size(); // expected-note {{is used here}}
}

// A std::function member whose result carries a borrow is refused where it
// is declared.
struct FunctionHolder {
  std::function<std::string_view()> f; // expected-error {{std::function returning a reference, pointer or view is not allowed in Safe C++}}
};

// A temporary std::function is held to the type rules a variable is: its
// result is tied to its arguments by the elision rule, not to what the
// erased target returns from.
int function_temporary_from_arg(const std::string &s) {
  // expected-error@+1 {{std::function returning a reference, pointer or view is not allowed in Safe C++}}
  return std::function<std::string_view(const std::string &)>(
      [](const std::string &x) -> std::string_view { return x; })(s).size();
}

// Safe: the object outlives the result, or the result carries no borrow.

int lambda_direct(const std::string &s) {
  auto lam = [](const std::string &x) -> std::string_view { return x; };
  std::string_view sv = lam(s);
  return sv.size();
}

int function_value() {
  return std::function<int()>([b = Box{}]() { return b.v; })();
}

int function_value_brace() {
  return std::function<int()>{[b = Box{}]() { return b.v; }}();
}

int function_value_from_arg(const std::string &s) {
  std::function<int(const std::string &)> f = [](const std::string &) {
    return 1;
  };
  return f(s);
}

// std::bind is refused even where its result would be safe.
int bind_value() {
  return std::bind([](const Box &x) { return x.v; }, Box{})(); // expected-error {{std::bind is not allowed in Safe C++; use a lambda instead}}
}

int bind_view_alive() {
  auto b = std::bind([](const std::string &s) -> std::string_view { return s; }, // expected-error {{std::bind is not allowed in Safe C++; use a lambda instead}}
                     std::string("x"));
  std::string_view sv = b();
  return sv.size();
}

int bind_reference_alive() {
  auto b = std::bind([](Box &x) -> int & { return x.v; }, Box{}); // expected-error {{std::bind is not allowed in Safe C++; use a lambda instead}}
  int &r = b();
  return r;
}

int bind_front_value() {
  return std::bind_front([](const Box &x) { return x.v; }, Box{})(); // expected-error {{std::bind_front is not allowed in Safe C++; use a lambda instead}}
}

int bind_back_value() {
  return std::bind_back([](const Box &x) { return x.v; }, Box{})(); // expected-error {{std::bind_back is not allowed in Safe C++; use a lambda instead}}
}

// Safe C++ fix notes.
// expected-note@70 {{use a standard container, algorithm or other listed alternative}}
// expected-note@82 {{use a standard container, algorithm or other listed alternative}}
// expected-note@95 {{use a standard container, algorithm or other listed alternative}}
// expected-note@95 {{store an owning type: std::string, std::vector, std::unique_ptr}}
// expected-note@95 {{or store an index into the container it points into}}
// expected-note@102 {{keep the reference, view or iterator in a variable of its own}}
// expected-note@102 {{use a standard container, algorithm or other listed alternative}}
// expected-note@104 {{keep the reference, view or iterator in a variable of its own}}
// expected-note@102 {{use your own class with [[clang::lifetime_params(a)]]}}
// expected-note@104 {{use your own class with [[clang::lifetime_params(a)]]}}
