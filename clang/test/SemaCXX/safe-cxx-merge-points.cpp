// Merge points: every place where several borrows meet in one value or one
// callee, so the checker could lose which owner each points into. Inside one
// function a borrow ends at any call that may free or move what it points
// into; that is sound only if each merge point is overlap-checked (two
// borrows of overlapping places, one of which can write, are refused) or
// refused outright. One accepted and one refused case per merge point.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -isystem %S/../../../safe-cxx-std -verify %t/coro.cpp

//--- sys/mp
#define _LIBCPP_VERSION 210000
namespace std {
inline namespace __1 {
struct in_place_t {
  explicit in_place_t() = default;
};
inline constexpr in_place_t in_place{};
template <class T> struct [[gsl::Owner]] vector {
  vector();
  vector(const vector &);
  ~vector();
  T &operator[](unsigned long i);
  void reserve(unsigned long n);
  void push_back(const T &);
  template <class... A> void emplace_back(A &&...a);
};
template <class T, unsigned long N> struct array {
  T elems[N];
  T &operator[](unsigned long i);
};
template <class T> struct optional {
  optional();
  template <class... A> explicit optional(in_place_t, A &&...a);
  ~optional();
  template <class... A> T &emplace(A &&...a);
};
template <class T> struct [[gsl::Pointer]] span {
  span();
  template <class U> span(const vector<U> &v [[clang::lifetimebound]]);
  template <unsigned long N> span(array<T, N> &a [[clang::lifetimebound]]);
  T &operator[](unsigned long i) const;
};
} // namespace __1
} // namespace std

//--- sys/coroutine
#pragma clang system_header
#pragma once
#define _LIBCPP_VERSION 1
namespace std {
template <class Ret, class... Args> struct coroutine_traits {
  using promise_type = typename Ret::promise_type;
};
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
  static coroutine_handle from_address(void *) noexcept;
  void *address() const noexcept;
  void resume() const;
  void *p_ = nullptr;
};
template <class P> struct coroutine_handle {
  static coroutine_handle from_promise(P &p) noexcept;
  static coroutine_handle from_address(void *) noexcept;
  void *address() const noexcept;
  explicit operator bool() const noexcept;
  bool done() const;
  void resume() const;
  void destroy() const;
  P &promise() const;
  operator coroutine_handle<>() const noexcept;
  void *p_ = nullptr;
};
coroutine_handle<> noop_coroutine() noexcept;
struct suspend_always {
  bool await_ready() const noexcept { return false; }
  void await_suspend(coroutine_handle<>) const noexcept {}
  void await_resume() const noexcept {}
};
} // namespace std

//--- sys/cstdlib
#pragma clang system_header
#pragma once
namespace std {
[[noreturn]] void abort();
}

//--- sys/exception
#pragma clang system_header
#pragma once
namespace std {
struct exception_ptr {
  exception_ptr() noexcept;
  exception_ptr(decltype(nullptr)) noexcept;
  explicit operator bool() const noexcept;
};
exception_ptr current_exception() noexcept;
[[noreturn]] void rethrow_exception(exception_ptr);
} // namespace std

//--- sys/utility
#pragma clang system_header
#pragma once
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> typename remove_reference<T>::type &&move(T &&t) noexcept;
template <class T> T &&forward(typename remove_reference<T>::type &t) noexcept;
template <class T, class U> T exchange(T &obj, U &&v);
} // namespace std

//--- sys/optional
#pragma clang system_header
#pragma once
namespace std {
template <class T> struct optional {
  template <class... A> T &emplace(A &&...);
  explicit operator bool() const noexcept;
  T &operator*() &;
};
} // namespace std

//--- sys/lib.h
#pragma clang system_header
#pragma once
#include <coroutine>
namespace std {
using size_t = decltype(sizeof(0));
template <class P> struct __bounded_iter;
template <class T> struct __bounded_iter<T *> {
  using iterator_category = int;
  T &operator*() const;
  __bounded_iter &operator++();
  bool operator!=(const __bounded_iter &) const;
};
template <class T> struct [[gsl::Owner]] vector {
  using iterator = __bounded_iter<T *>;
  vector();
  vector(const vector &);
  vector &operator=(const vector &);
  ~vector();
  iterator begin() const;
  iterator end() const;
  T &operator[](size_t i);
  void push_back(const T &);
  void clear();
};
template <class C> struct [[gsl::Owner]] basic_string {
  basic_string(const C *);
  basic_string(const basic_string &);
  ~basic_string();
  size_t size() const;
};
using string = basic_string<char>;
template <class C> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view(const basic_string<C> &s [[clang::lifetimebound]]);
};
using string_view = basic_string_view<char>;
template <class T> struct [[gsl::Pointer]] span {
  span(vector<T> &v [[clang::lifetimebound]]);
};
template <class T> struct shared_ptr {
  shared_ptr();
  shared_ptr(const shared_ptr &);
  ~shared_ptr();
};
struct mutex {
  mutex();
  ~mutex();
  void lock();
  void unlock();
};
template <class M> struct lock_guard {
  explicit lock_guard(M &m);
  ~lock_guard();
  M &m_;
};
} // namespace std

// A library coroutine type whose promise awaits anything: what it is given
// must still be a trusted awaitable.
namespace lib {
struct open_task {
  struct promise_type {
    open_task get_return_object();
    std::suspend_always initial_suspend() noexcept;
    std::suspend_always final_suspend() noexcept;
    void return_void();
    void unhandled_exception();
  };
};
} // namespace lib

//--- use.cpp
#include <mp>

struct Node {
  std::vector<Node> children;
  int value = 42;
};
using Views = std::vector<std::span<Node>>;

class Two {
  std::span<Node> x, y;

public:
  Two(std::span<Node> p, std::span<Node> q) : x(p), y(q) {}
  void run() const;
};

// 1. A call: its arguments, and the borrows the object and each argument
// already hold.
void take(Views vs, std::span<Node> b);
class One {
  std::span<Node> a;

public:
  explicit One(std::span<Node> x) : a(x) {}
  void use(std::span<Node> b) const;
};
void call_ok(std::vector<Node> &r1, std::vector<Node> &r2) {
  Views vs;
  vs.push_back(std::span<Node>(r1));
  take(vs, std::span<Node>(r2));
  One o{std::span<Node>(r1)};
  o.use(std::span<Node>(r2));
}
void call_bad(std::vector<Node> &roots) { // expected-error {{the result of 'std::span<Node>(roots[0].children)' points into 'roots'}}
  Views vs;
  vs.push_back(std::span<Node>(roots));
  take(vs, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}} expected-note {{this call may move or free}} expected-note {{is used here}}
}
void receiver_bad(std::vector<Node> &roots) { // expected-error {{the result of 'std::span<Node>(roots[0].children)' points into 'roots'}} expected-error {{'o' points into 'roots'}}
  One o{std::span<Node>(roots)};
  o.use(std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}} expected-note 2 {{this call may move or free}} expected-note 2 {{is used here}}
}

// 2. An aggregate: a braced array of views compares them pairwise.
void aggregate_ok(std::vector<Node> &r1, std::vector<Node> &r2) {
  std::array<std::span<Node>, 2> t{std::span<Node>(r1), std::span<Node>(r2)};
}
void aggregate_bad(std::vector<Node> &roots) {
  std::array<std::span<Node>, 2> t{std::span<Node>(roots), std::span<Node>(roots[0].children)}; // expected-error {{this view overlaps one already in the container; a function given the container could}}
}

// 3. A constructor, written or run by the library (emplace_back, emplace,
// in_place), which forwards the views to Two's constructor unseen.
void ctor_ok(std::vector<Node> &r1, std::vector<Node> &r2) {
  std::span<Node> a(r1), b(r2);
  Two t(a, b);
  std::vector<Two> v;
  v.emplace_back(a, b);
  std::optional<Two> o(std::in_place, a, b);
  o.emplace(a, b);
}
void ctor_bad(std::vector<Node> &roots) { // expected-error {{the result of 'std::span<Node>(roots[0].children)' points into 'roots'}}
  std::span<Node> a(roots);
  Two t(a, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}} expected-note {{this call may move or free}} expected-note {{is used here}}
}
void emplace_back_bad(std::vector<Node> &roots) {
  std::span<Node> a(roots);
  std::vector<Two> v;
  v.emplace_back(a, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}}
}
void in_place_bad(std::vector<Node> &roots) {
  std::span<Node> a(roots);
  std::optional<Two> o(std::in_place, a, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}}
}
void emplace_bad(std::vector<Node> &roots) {
  std::span<Node> a(roots);
  std::optional<Two> o;
  o.emplace(a, std::span<Node>(roots[0].children)); // expected-error {{'std::span<Node>(roots[0].children)' overlaps another argument the callee takes as a mutable borrow}}
}

// 4. A lambda: a capture and a parameter of the call.
void lambda_ok(std::vector<Node> &r1, std::vector<Node> &r2) {
  const std::vector<Node> &c = r1;
  [&c](std::vector<Node> &w) { (void)c; }(r2);
}
void lambda_bad(std::vector<Node> &roots) {
  const std::vector<Node> &c = roots;
  [&c](std::vector<Node> &w) { (void)c; }(roots); // expected-error {{'roots' overlaps another argument the callee takes as a mutable borrow; a write through it could change or}}
}

// 5. A store of a view into an element of a value that already holds one.
void store_ok(std::vector<Node> &r1, std::vector<Node> &r2) {
  std::array<std::span<Node>, 2> t{};
  t[0] = std::span<Node>(r1);
  t[1] = std::span<Node>(r2);
}
void store_bad(std::vector<Node> &roots) {
  std::array<std::span<Node>, 2> t{};
  t[0] = std::span<Node>(roots);
  t[1] = std::span<Node>(roots[0].children); // expected-error {{this view overlaps one already in the container; a function given the container could}}
}

// Safe C++ fix notes.
// expected-note@37 {{pass the object once}}
// expected-note@37 {{or copy what the call needs into a local first}}
// expected-note@41 {{pass the object once}}
// expected-note@41 {{or copy what the call needs into a local first}}
// expected-note@49 {{keep views that overlap in separate containers}}
// expected-note@49 {{or store indices}}
// expected-note@64 {{pass the object once}}
// expected-note@64 {{or copy what the call needs into a local first}}
// expected-note@69 {{pass the object once}}
// expected-note@69 {{or copy what the call needs into a local first}}
// expected-note@73 {{pass the object once}}
// expected-note@73 {{or copy what the call needs into a local first}}
// expected-note@78 {{pass the object once}}
// expected-note@78 {{or copy what the call needs into a local first}}
// expected-note@88 {{pass the object once}}
// expected-note@88 {{or copy what the call needs into a local first}}
// expected-note@100 {{keep views that overlap in separate containers}}
// expected-note@100 {{or store indices}}

//--- coro.cpp
// 6. A coroutine frame holds only parameters that cannot write, so no two of
// them conflict while it is suspended; the call compares them as any call.
#include <coroutine>
#include <lib.h>
#include <safe/task.hpp>

safe::task<int> reads(std::span<const int> a, std::span<const int> b) {
  co_return 0;
}
safe::task<int> writes(std::span<int> a) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  co_return 0;
}
