// The attribute spellings of the API notes keys in
// clang/test/APINotes/safecxx-library-kind.cpp, written in the library's own
// header: [[clang::safe_cxx_kind(library)]] is SafeCXXKind: library, and
// [[clang::safe_cxx_callable(yes|no)]] is SafeCXXCallable: true|false. use.cpp
// is the same file and gets the same verdicts. In checked code the attributes
// are refused: they are claims about a library.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -verify=checked %t/checked.cpp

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

//--- sys/lib.h
#pragma clang system_header
#pragma once
#include <coroutine>
namespace lib {
struct [[gsl::Owner]] task {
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
  bool done() const;
  [[clang::safe_cxx_callable(no)]] void resume();
  void *h_ = nullptr;
};
class pool;
class mutex;
struct [[clang::safe_cxx_kind(library)]] lock_op {
  lock_op(mutex &m) : m_(&m) {}
  bool await_ready() const noexcept;
  mutex *m_;
};
class [[clang::safe_cxx_kind(library)]] mutex {
public:
  mutex();
  bool try_lock();
  void unlock();
  lock_op lock() { return lock_op(*this); }
  [[clang::safe_cxx_callable(no)]] void *native_handle();
private:
  void *state_ = nullptr;
};
enum class status { ok, failed };
[[clang::safe_cxx_callable(yes)]] int code(status s);
int other(status s);
// Library code: calls what checked code may not.
template <class F> [[clang::safe_cxx_callable(yes)]] void drive(F f) {
  task t = f();
  t.resume();
}
} // namespace lib

//--- use.cpp
#include <lib.h>
lib::task work() { co_return; }
int use(lib::mutex &m) {
  if (m.try_lock())
    m.unlock();
  auto op = m.lock();
  (void)op.await_ready();
  (void)m.native_handle(); // expected-error {{'native_handle' is not allowed in Safe C++; the library's API notes say checked code may not call it (SafeCXXCallable: false)}}
  lib::drive(work);        // calls task::resume inside the library: fine
  lib::task t = work();
  t.resume(); // expected-error {{'resume' is not allowed in Safe C++; the library's API notes say checked code may not call it}}
  (void)t.done();
  (void)lib::other(lib::status::ok); // expected-error {{'other' is not allowed in Safe C++; it is not on the Safe C++ library list}}
  return lib::code(lib::status::ok);
}
// lock() returns a library class: it borrows the mutex.
lib::lock_op escape() {
  lib::mutex m;
  return m.lock(); // expected-error {{stack memory associated with local variable 'm' is returned}} expected-note {{returned here}} expected-warning {{address of stack memory associated with local variable 'm' returned}}
}

//--- checked.cpp
class [[clang::safe_cxx_kind(library)]] mine {}; // checked-error {{[[clang::safe_cxx_kind]] in checked code is not allowed in Safe C++}}
[[clang::safe_cxx_callable(no)]] void f(); // checked-error {{[[clang::safe_cxx_callable]] in checked code is not allowed in Safe C++}}
