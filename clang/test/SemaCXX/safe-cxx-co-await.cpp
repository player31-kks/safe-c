// co_await with safe::task (safe-cxx-std/safe/task.hpp, the real header, over
// mock std headers). Only a trusted awaitable may be awaited; a task's result
// borrows its parameters like any coroutine's; what the frame holds across a
// co_await must be safe to send to another thread, and no lock may be held
// there.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -isystem %S/../../../safe-cxx-std -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -isystem %S/../../../safe-cxx-std -verify %t/only-tasks.cpp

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
#include <coroutine>
#include <lib.h>
#include <safe/task.hpp>

safe::task<int> length(const std::string &s) { co_return static_cast<int>(s.size()); }
safe::task<int> one() { co_return 1; }
safe::task<void> nothing() { co_return; }
safe::task<int> total(const std::vector<int> &v) { co_return 0; }

// Accepted: a task awaiting another, a const reference parameter awaited at
// once, a stored task awaited later, sync_wait.
safe::task<int> awaits_another(const std::string &s) {
  int a = co_await length(s);
  co_await nothing();
  std::vector<int> owned;
  int b = co_await length(s);
  co_return a + b;
}

safe::task<int> temporary_awaited_at_once() {
  co_return co_await length(std::string("abc"));
}

safe::task<int> stored_then_awaited(const std::string &s) {
  auto t = length(s);
  co_return co_await t;
}

safe::task<int> accumulate(const std::string &s) {
  int n = 0;
  n += co_await length(s);
  co_return n;
}

safe::task<int> lock_released_before(const std::string &s) {
  std::mutex m;
  int n = 0;
  {
    std::lock_guard<std::mutex> g(m);
    n = 1;
  }
  n += co_await length(s);
  co_return n;
}

// A borrow of a frame local is fine across a suspension: the frame does not
// move, and nothing else can reach it while it waits.
safe::task<int> borrow_across(std::vector<int> v) {
  const int &r = v[0];
  co_await nothing();
  co_return r;
}

struct Counter {
  std::vector<int> n;
  safe::task<int> size() const { co_return co_await total(n); }
};

int run_to_end() {
  std::string s("abc");
  Counter c;
  return safe::sync_wait(awaits_another(s)) + safe::sync_wait(c.size());
}

// Refused: a task made from a temporary, stored and awaited later.
int temporary_argument_stored() {
  auto t = length("abc"); // expected-error {{temporary object does not live long enough}} expected-error {{this variable's destructor may read a borrow of a variable declared after it; on every}} expected-note {{destroyed here}}
  return safe::sync_wait(t); // expected-note {{later used here}}
}

// What a stored task borrows may not change before it runs.
int changed_before_run() {
  std::vector<int> v;
  auto t = total(v); // expected-error {{points into 'v', which a later call may move or free}}
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  return safe::sync_wait(t); // expected-note {{is used here}}
}

// The suspension drops no fact: a change after it still ends the borrow.
safe::task<int> invalidated_across(std::vector<int> v) {
  const int &r = v[0]; // expected-error {{'r' points into 'v', which a later call may move or free before 'r' is used}}
  co_await nothing();
  v.push_back(1); // expected-note {{this call may move or free what 'v' holds}}
  co_return r; // expected-note {{'r' is used here}}
}

// A lock held across co_await.
safe::task<int> lock_across() {
  std::mutex m;
  std::lock_guard<std::mutex> g(m); // expected-error {{a lock held across co_await is not allowed in Safe C++; end the guard's scope before the co_await}}
  co_return co_await one();
}

// Values not safe to send to another thread, alive across co_await.
safe::task<int> shared_across() {
  std::shared_ptr<int> p; // expected-error {{a value that is not safe to send to another thread alive across co_await is not allowed in Safe C++}}
  co_return co_await one();
}

safe::task<int> shared_const_ok() {
  std::shared_ptr<const int> p;
  co_return co_await one();
}

safe::task<int> shared_scope_ends_first() {
  {
    std::shared_ptr<int> p;
  }
  co_return co_await one();
}

int take(const std::shared_ptr<int> &, int);
safe::task<int> temporary_across() {
  co_return take(std::shared_ptr<int>(), co_await one()); // expected-error {{a value that is not safe to send to another thread alive across co_await}}
}

// A view is a reference to its elements: read-only chars may be read from
// any thread, and a writable span of ints may move with the task. How long
// the borrow lasts is the task's borrow of its arguments. A writable view
// is still refused by the rule for coroutine parameters it can write through.
safe::task<int> view_parameter(std::string_view s) {
  co_return co_await one();
}
safe::task<int> writable_span_parameter(std::span<int> s) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  co_return co_await one();
}
safe::task<int> span_of_shared_parameter(
    std::span<const std::shared_ptr<int>> s) { // expected-error {{a task parameter that is not safe to send to another thread}}
  co_return co_await one();
}
safe::task<int> view_of_temporary() {
  safe::task<int> t = view_parameter(std::string("abc")); // expected-error {{temporary object does not live long enough}} expected-error {{this variable's destructor may read a borrow of a variable declared after it; on every}} expected-note {{destroyed here}}
  co_return co_await t; // expected-note {{later used here}}
}

safe::task<int> reference_to_non_sync(const std::shared_ptr<int> &p) { // expected-error {{a task parameter that is not safe to send to another thread}}
  co_return co_await one();
}

struct Holder {
  std::shared_ptr<int> p;
  safe::task<int> get() const { // expected-error {{a member task of a class that is not safe to share between threads}}
    co_return co_await one();
  }
};

// A user-written awaiter, even under a library promise that awaits anything.
struct Mine {
  bool await_ready() const { return true; }
  template <class H> void await_suspend(H) const {} // expected-error {{'std::coroutine_handle' is not on the Safe C++ library list; the checker does not know}} expected-error {{holds a borrow inside a class that doesn't declare lifetime parameters}} expected-note {{use your own class with [[clang::lifetime_params(a)]]}}
  int await_resume() const { return 1; }
};
lib::open_task user_awaiter() {
  co_await Mine{}; // expected-note {{in instantiation of}} // expected-error {{co_await of an awaitable that is not from a trusted header is not allowed; another}}
}

int handle_in_user_code() {
  std::coroutine_handle<> h; // expected-error {{'std::coroutine_handle' is not on the Safe C++ library list; the checker does not know}} expected-error {{'h' holds a borrow inside a class that doesn't declare lifetime parameters; the checker cannot tell how long that borrow lives}} expected-error {{'coroutine_handle' is not on the Safe C++ library list; the checker does not know what it}} expected-error {{a temporary of a class that holds a borrow}}
  return h.address() ? 1 : 0; // expected-error {{'address' is not on the Safe C++ library list; the checker does not know what it keeps,}}
}

int capturing_lambda() {
  std::string s("x");
  auto f = [s]() -> safe::task<int> { co_return co_await length(s); }; // expected-error {{a coroutine lambda with captures is not allowed; the captures live in the lambda object,}}
  return safe::sync_wait(f());
}

// A captureless lambda's frame and a template instantiation's are checked too.
int lambda_frame() {
  auto f = []() -> safe::task<int> {
    std::shared_ptr<int> p; // expected-error {{a value that is not safe to send to another thread alive across co_await}}
    co_return co_await one();
  };
  return safe::sync_wait(f());
}

template <class T> safe::task<int> generic_across() {
  T p; // expected-error {{a value that is not safe to send to another thread alive across co_await}}
  co_return co_await one();
}
int use_generic() {
  return safe::sync_wait(generic_across<std::shared_ptr<int>>()) + // expected-note {{in instantiation of}}
         safe::sync_wait(generic_across<std::vector<int>>());
}

// The iterators of a range-for whose body awaits are alive across it.
safe::task<int> range_for_awaits(const std::vector<int> &v) {
  int n = 0;
  for (int x : v) // expected-error 2 {{a value that is not safe to send to another thread alive across co_await}}
    n += x + co_await one();
  co_return n;
}

safe::task<int> index_loop(const std::vector<std::string> &v) {
  int n = 0;
  for (std::size_t i = 0; i < 3; ++i)
    n += co_await one();
  co_return n;
}

// Safe C++ fix notes.
// expected-note@67 {{declare what it borrows before it}}
// expected-note@132 {{declare what it borrows before it}}
// expected-note@158 {{use a standard container, algorithm or other listed alternative}}
// expected-note@158 {{keep the reference, view or iterator in a variable of its own}}
// expected-note@158 {{use a standard container, algorithm or other listed alternative}}
// expected-note@159 {{use a standard container, algorithm or other listed alternative}}
// expected-note@150 {{use a standard container, algorithm or other listed alternative}}

// Safe C++ fix notes.
// expected-note@154 {{await a safe::task<T> from <safe/task.hpp>}}
// expected-note@164 {{pass what it needs as parameters}}
// expected-note@150 {{take the reference, view or iterator as a parameter of its own}}
// expected-note@158 {{use your own class with [[clang::lifetime_params(a)]]}}

//--- only-tasks.cpp
// A hard error stops the later checks, so this one is on its own.
#include <coroutine>
#include <lib.h>
#include <safe/task.hpp>
struct Mine {
  bool await_ready() const { return true; }
  void await_suspend(int) const {}
  int await_resume() const { return 1; }
};
// safe::task's body may await only another task.
safe::task<int> awaits_user_type() {
  co_await Mine{}; // expected-error {{call to deleted member function 'await_transform'}} expected-note {{implicitly required by 'co_await' here}}
  co_return 0;
}
// expected-note@safe/task.hpp:* {{explicitly deleted}}
// expected-note@safe/task.hpp:* 2 {{candidate template ignored}}
// expected-note@*:* {{1 function body with errors was not checked}}
