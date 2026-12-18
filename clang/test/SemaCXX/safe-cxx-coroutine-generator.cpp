// Coroutines with safe::generator (safe-cxx-std/safe/generator.hpp, the real
// header, over mock std headers). A coroutine's result borrows every
// parameter that can carry a borrow, and *this for a member coroutine, since
// the frame keeps them; a reference *it gives borrows the iterator, which ++
// moves on.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -isystem %t/sys -isystem %S/../../../safe-cxx-std -verify %t/use.cpp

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

//--- sys/memory
#pragma clang system_header
#pragma once
namespace std {
template <class T> T *addressof(T &r) noexcept { return __builtin_addressof(r); }
}

//--- sys/utility
#pragma clang system_header
#pragma once
namespace std {
template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> typename remove_reference<T>::type &&move(T &&t) noexcept;
template <class T, class U> T exchange(T &obj, U &&v);
} // namespace std

//--- sys/lib.h
#pragma clang system_header
#pragma once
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
  using iterator = __bounded_iter<C *>;
  basic_string(const C *);
  basic_string(const basic_string &);
  ~basic_string();
  iterator begin() const;
  iterator end() const;
};
using string = basic_string<char>;
template <class C> struct [[gsl::Pointer]] basic_string_view {
  basic_string_view(const basic_string<C> &s [[clang::lifetimebound]]);
};
using string_view = basic_string_view<char>;
} // namespace std

//--- use.cpp
#include <coroutine>
#include <lib.h>
#include <safe/generator.hpp>

safe::generator<int> each(const std::vector<int> &v) {
  for (int x : v)
    co_yield x;
}

safe::generator<char> chars(std::string s) {
  for (char c : s)
    co_yield c;
}

struct Counter {
  std::vector<int> n;
  safe::generator<int> count() const {
    for (int x : n)
      co_yield x;
  }
};

int over_local_vector() {
  std::vector<int> v;
  int s = 0;
  for (int x : each(v))
    s += x;
  return s;
}

int string_by_value() {
  int s = 0;
  for (char c : chars("abc"))
    s += c;
  return s;
}

int member_while_alive() {
  Counter c;
  int s = 0;
  for (int x : c.count())
    s += x;
  return s;
}

int frame_locals_across_yield_are_fine() {
  auto lambda = []() -> safe::generator<int> {
    std::vector<int> local;
    for (int x : local)
      co_yield x;
  };
  int s = 0;
  for (int x : lambda())
    s += x;
  return s;
}

int container_cleared() {
  std::vector<int> v;
  auto g = each(v); // expected-error {{the range-for loop's iterator points into 'v', which a later call may move or free before the range-for loop's iterator is used}}
  v.clear(); // expected-note {{this call may move or free what 'v' holds}}
  int s = 0;
  for (int x : g) // expected-note {{the range-for loop's iterator is used here}}
    s += x;
  return s;
}

safe::generator<char> chars_ref(const std::string &s) {
  for (char c : s)
    co_yield c;
}

int temporary_argument() {
  auto g = chars_ref("abc"); // expected-error {{temporary object does not live long enough}} expected-error {{a variable whose destructor may read what it borrows}} expected-note {{destroyed here}}
  int s = 0;
  for (char c : g) // expected-note {{later used here}}
    s += c;
  return s;
}

int capturing_lambda() {
  int k = 1;
  auto f = [k]() -> safe::generator<int> { co_yield k; }; // expected-error {{a coroutine lambda with captures is not allowed in Safe C++; pass what it needs as parameters}}
  int s = 0;
  for (int x : f())
    s += x;
  return s;
}

int yielded_reference_after_increment() {
  std::vector<int> v;
  auto g = each(v);
  auto it = g.begin();
  const int &r = *it; // expected-error {{'r' points into 'it', which a later call may move or free before 'r' is used}}
  ++it; // expected-note {{this call may move or free what 'it' holds}}
  return r; // expected-note {{'r' is used here}}
}

int object_replaced_while_member_coroutine_lives() {
  Counter c;
  auto g = c.count(); // expected-error {{points into 'c', which a later call may move or free}}
  c = Counter(); // expected-note {{this call may move or free what 'c' holds}}
  int s = 0;
  for (int x : g) // expected-note {{the range-for loop's iterator is used here}}
    s += x;
  return s;
}

int handle_in_user_code() {
  std::coroutine_handle<> h; // expected-error {{std::coroutine_handle is not allowed in Safe C++}} expected-error {{'coroutine_handle' is not allowed in Safe C++}} expected-error {{a variable whose type holds a borrow inside a class}} expected-error {{a temporary of a class that holds a borrow}}
  return h.address() ? 1 : 0; // expected-error {{'address' is not allowed in Safe C++}}
}

// What leaves through co_yield goes to the promise, which the borrow checker
// does not follow: a view of a frame local would outlive it.
safe::generator<std::string_view> views() { // expected-error {{returning a class that holds a reference, pointer, view or iterator}}
  std::string s("abc");
  co_yield std::string_view(s); // expected-error {{co_yield of a reference, pointer, view or iterator is not allowed in Safe C++}}
}

// The body runs at each resume, where the caller cannot see its writes.
safe::generator<int> grow(std::vector<int> &v) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  co_yield 1;
  v.push_back(1);
}

struct Bag {
  std::vector<int> v;
  safe::generator<int> fill() { // expected-error {{a non-const member coroutine is not allowed in Safe C++}}
    co_yield 1;
    v.push_back(1);
  }
};

// A promise decides when the frame is freed and gets *this in
// get_return_object; only a trusted one is allowed.
struct Task {
  struct promise_type {
    Task get_return_object() { return Task(); }
    std::suspend_always initial_suspend() { return {}; } // expected-error {{std::suspend_always is not allowed in Safe C++}}
    std::suspend_always final_suspend() noexcept { return {}; } // expected-error {{std::suspend_always is not allowed in Safe C++}}
    void return_void() {}
    void unhandled_exception() {}
  };
};
Task user_promise() { co_return; } // expected-error {{a coroutine whose promise type is not from a trusted header is not allowed in Safe C++}}
