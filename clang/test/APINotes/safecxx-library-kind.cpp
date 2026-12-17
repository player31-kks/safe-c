// API notes keys for a library's classes and functions under -fsafe-cxx:
//   SafeCXXKind: library   a plain library class (a mutex, an executor): checked
//                          code may call its methods; unlike owner it claims no
//                          container semantics, unlike view no borrow, and its
//                          fields hold no borrows. A method's result that may
//                          hold a borrow borrows the object.
//   SafeCXXCallable: false checked code may not call this function; the
//                          library's own templates still may (Availability:
//                          none would break them too).
//   SafeCXXCallable: true  vouches for a free function its parameters do not.
// Each key attaches the attribute a library may write in its header instead
// ([[clang::safe_cxx_kind(library)]], [[clang::safe_cxx_callable(yes|no)]]);
// SemaCXX/safe-cxx-library-kind-attr.cpp checks the same file with those.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -fapinotes -isystem %t/sys -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/sys -verify=nonotes %t/plain.cpp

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
  bool done() const;
  void resume();
  void *h_ = nullptr;
};
class pool;
class mutex;
struct lock_op {
  lock_op(mutex &m) : m_(&m) {}
  bool await_ready() const noexcept;
  mutex *m_;
};
class mutex {
public:
  mutex();
  bool try_lock();
  void unlock();
  lock_op lock() { return lock_op(*this); }
  void *native_handle();
private:
  void *state_ = nullptr;
};
enum class status { ok, failed };
int code(status s);
int other(status s);
// Library code: calls what checked code may not.
template <class F> void drive(F f) {
  task t = f();
  t.resume();
}
} // namespace lib

//--- sys/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Functions:
      - Name: code
        SafeCXXCallable: true
      - Name: drive
        SafeCXXCallable: true
    Tags:
      - Name: task
        SafeCXXKind: owner
        Methods:
          - Name: resume
            SafeCXXCallable: false
      - Name: mutex
        SafeCXXKind: library
        Methods:
          - Name: native_handle
            SafeCXXCallable: false
      - Name: lock_op
        SafeCXXKind: library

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

//--- plain.cpp
// Without the notes the mutex is an unknown class whose raw pointer fields
// may borrow, and nothing of the library is callable.
#include <lib.h>
void use(lib::mutex &m) { // nonotes-error {{a parameter that is a non-const reference to a reference, pointer, view or iterator}} nonotes-error {{a parameter whose type holds a borrow inside a class}}
  m.unlock(); // nonotes-error {{'unlock' is not allowed in Safe C++; it is not on the Safe C++ library list}}
  (void)lib::code(lib::status::ok); // nonotes-error {{'code' is not allowed in Safe C++}}
}
