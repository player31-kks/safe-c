// Safe C++ library marks, written two ways: as API notes (notes/) and as
// attributes in the library's own header (attrs/). use.cpp is one file, run
// against each, and gets the same verdicts.
//
//   notes key                attribute in the header
//   TrustedInterface: true   [[clang::trusted_interface]], on a class or a
//                            function; or capability("...") on a lock class
//   UnsafeBufferUsage: true  [[clang::unsafe_buffer_usage]]
//
// On a class, TrustedInterface means: checked code may call its methods;
// unlike owner it claims no container semantics, unlike view no borrow, and
// its fields hold no borrows. A method's result that may hold a borrow borrows the object. A
// lock (Thread Safety Analysis capability) is a library class without a mark.
// On a function, TrustedInterface vouches for it where its parameters do not.
// unsafe_buffer_usage keeps a function from checked code; the library's own
// templates still call it (Availability: none would break them too).
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -fapinotes -isystem %t/common -isystem %t/notes -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/common -isystem %t/attrs -verify %t/use.cpp
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fcxx-exceptions -fexceptions -isystem %t/common -isystem %t/notes -verify=nonotes %t/plain.cpp

//--- common/coroutine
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

//--- notes/lib.h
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

//--- notes/APINotes.apinotes
Name: lib
Namespaces:
  - Name: lib
    Functions:
      - Name: code
        TrustedInterface: true
      - Name: drive
        TrustedInterface: true
    Tags:
      - Name: task
        SafeCXXKind: owner
        Methods:
          - Name: resume
            UnsafeBufferUsage: true
      - Name: mutex
        TrustedInterface: true
        Methods:
          - Name: native_handle
            UnsafeBufferUsage: true
      - Name: lock_op
        TrustedInterface: true

//--- attrs/lib.h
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
  [[clang::unsafe_buffer_usage]] void resume();
  void *h_ = nullptr;
};
class mutex;
struct [[clang::trusted_interface]] lock_op {
  lock_op(mutex &m) : m_(&m) {}
  bool await_ready() const noexcept;
  mutex *m_;
};
// A lock: Thread Safety Analysis capability makes it a library class.
class __attribute__((capability("mutex"))) mutex {
public:
  mutex();
  bool try_lock();
  void unlock();
  lock_op lock() { return lock_op(*this); }
  [[clang::unsafe_buffer_usage]] void *native_handle();
private:
  void *state_ = nullptr;
};
enum class status { ok, failed };
[[clang::trusted_interface]] int code(status s);
int other(status s);
// Library code: calls what checked code may not.
template <class F> [[clang::trusted_interface]] void drive(F f) {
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
  (void)m.native_handle(); // expected-error {{'native_handle', marked [[clang::unsafe_buffer_usage]], is not allowed in Safe C++}}
  lib::drive(work);        // calls task::resume inside the library: fine
  lib::task t = work();
  t.resume(); // expected-error {{'resume', marked [[clang::unsafe_buffer_usage]], is not allowed in Safe C++}}
  (void)t.done();
  (void)lib::other(lib::status::ok); // expected-error {{'other' is not on the Safe C++ library list; the checker does not know what it keeps,}}
  return lib::code(lib::status::ok);
}
// lock() returns a library class: it borrows the mutex.
lib::lock_op escape() {
  lib::mutex m;
  return m.lock(); // expected-error {{stack memory associated with local variable 'm' is returned}} expected-note {{returned here}} expected-warning {{address of stack memory associated with local variable 'm' returned}}
}

// Safe C++ fix notes.
// expected-note@13 {{use a standard container, algorithm or other listed alternative}}

//--- plain.cpp
// Without the notes the mutex is an unknown class whose raw pointer fields
// may borrow, and nothing of the library is callable.
#include <lib.h>
void use(lib::mutex &m) { // nonotes-error {{parameter 'm' lets the function re-point the caller's reference}} nonotes-note {{return the new view}} nonotes-note {{or mark the parameters it stores [[clang::lifetime_capture_by(m)]]}} nonotes-error {{parameter type 'lib::mutex' holds a borrow inside a class that doesn't declare lifetime parameters}} nonotes-note {{use your own class with [[clang::lifetime_params(a)]]}}
  m.unlock(); // nonotes-error {{'unlock' is not on the Safe C++ library list}} nonotes-note {{use a standard container}}
  (void)lib::code(lib::status::ok); // nonotes-error {{'code' is not on the Safe C++ library list}} nonotes-note {{use a standard container}}
}

// Safe C++ fix notes.
// nonotes-note@4 {{take the reference, view or iterator as a parameter of its own}}

