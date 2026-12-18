// A library function or constructor (a system header, outside std) whose
// declaration states no lifetimes, given an argument that may hold a borrow (a
// reference, a view, or a library class such as a task whose frame borrows),
// and returning a class: its result borrows every such argument, as a
// body-less function returning a view does. Before, the tie was made only for
// a view result, so a task borrowing a local passed through wrap() unseen and
// the result outlived the local (libcoro's when_all, a stack-use-after-scope).
// Explicit lifetimes (Lifetimebound, [[clang::lifetimes]]) still say exactly
// what it borrows. A library class passed by rvalue reference is moved in.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -fapinotes -isystem %t/sys -verify %t/use.cpp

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

//--- sys/memory
#pragma clang system_header
#pragma once
namespace std {
template <class T> class unique_ptr {
public:
  unique_ptr(unique_ptr &&o) noexcept : p_(o.p_) { o.p_ = nullptr; }
  ~unique_ptr() { delete p_; }
  T &operator*() const { return *p_; }
private:
  T *p_ = nullptr;
};
template <class T, class... A> unique_ptr<T> make_unique(A &&...a);
template <class T> T &&move(T &t) noexcept { return static_cast<T &&>(t); }
} // namespace std

//--- sys/lib.h
#pragma clang system_header
#pragma once
#include <coroutine>
#include <memory>
namespace lib {
struct task {
  struct promise_type {
    task get_return_object() noexcept;
    std::suspend_always initial_suspend() noexcept { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    void return_void() noexcept {}
    void unhandled_exception() noexcept {}
  };
  task(task &&o) noexcept : h_(o.h_) { o.h_ = nullptr; }
  task(const task &) = delete;
  ~task();
  void *h_ = nullptr;
};
struct awaitable {
  awaitable(task t);
  awaitable(awaitable &&) noexcept;
  ~awaitable();
  bool done() const;
  task t_;
};
awaitable wrap(task t);
template <class... T> awaitable wrap_all(T &&...t);
void run(awaitable a);
class event {
public:
  event();
  bool is_set() const;
private:
  void *waiters_ = nullptr;
};
// A factory whose std result holds a library class: tied like a direct one.
std::unique_ptr<task> make(event &e);
// Keeps a pointer to what it is built from.
class holder {
public:
  explicit holder(const int &r) : p_(&r) {}
  int get() const { return *p_; }
private:
  const int *p_;
};
} // namespace lib

//--- sys/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Tags:
      - Name: task
        SafeCXXKind: owner
      - Name: awaitable
        SafeCXXKind: owner
      - Name: holder
        TrustedInterface: true
      - Name: event
        TrustedInterface: true
  # What safecxx-std.apinotes says of the real class the mock stands for.
  - Name: std
    Tags:
      - Name: unique_ptr
        SafeCXXOwns: true

//--- use.cpp
#include <lib.h>
#include <memory>
lib::task wait(const int &e) { (void)e; co_return; }
lib::task idle() { co_return; }

lib::awaitable by_function() {
  int e = 1;
  return lib::wrap(wait(e)); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
}

lib::awaitable by_constructor() {
  int e = 1;
  return lib::awaitable(wait(e)); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
}

lib::awaitable by_pack() {
  int e = 1;
  return lib::wrap_all(wait(e)); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
}

// libcoro's when_all, reduced: the lambda's local is gone when w is run.
void h2() {
  auto w = [] { int e = 1; return lib::wrap(wait(e)); }(); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
  lib::run(static_cast<lib::awaitable &&>(w));
}

// A task borrowing what outlives the result.
void fine(const int &outer) {
  lib::run(lib::wrap(wait(outer)));
  lib::awaitable a = lib::wrap(wait(outer));
  lib::awaitable b = lib::wrap_all(wait(outer), wait(outer));
  lib::run(static_cast<lib::awaitable &&>(a));
  lib::run(static_cast<lib::awaitable &&>(b));
}

// A library constructor that states no lifetimes keeps a borrow of its
// arguments: built directly, the borrow is tracked; built inside a standard
// library object (make_unique, make_shared, emplace), it would not be.
lib::holder direct() {
  int x = 1;
  return lib::holder(x); // expected-error {{stack memory associated with local variable 'x' is returned}} expected-note {{returned here}}
}
int forwarded(const int &x) {
  std::unique_ptr<lib::holder> h = std::make_unique<lib::holder>(x); // expected-error {{building a library class that may keep a borrow of its arguments inside a standard library object}}
  return (*h).get();
}

// A std template result (unique_ptr<task>) holding a library class.
std::unique_ptr<lib::task> factory() {
  lib::event e;
  return lib::make(e); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
}

// A named object passed by rvalue reference may be kept by reference: the
// result borrows it too, not only what it borrows. A temporary (wrap_all(wait(
// outer)) in fine() above) is moved in.
lib::awaitable named_move() {
  lib::task t = idle();
  return lib::wrap_all(std::move(t)); // expected-error {{stack memory associated with local variable 't' is returned}} expected-note {{returned here}}
}
lib::awaitable named_cast() {
  lib::task t = idle();
  return lib::wrap_all(static_cast<lib::task &&>(t)); // expected-error {{stack memory associated with local variable 't' is returned}} expected-note {{returned here}}
}

// Safe C++ fix notes.
// expected-note@44 {{build it as a local variable (its borrows are then tracked)}}
// expected-note@44 {{or from owned values}}
