// A coroutine may take T& when the library's notes declare T shareable
// (ThreadAccess: shareable): its non-const members are claimed safe while
// other threads, and so the caller, hold borrows of it. co_await may hand back
// a view when the awaiter is a view: the result borrows what the awaiter
// borrows (an async mutex's guard borrows the mutex), and the borrow checker
// follows it from there. Everything else stays refused.
// RUN: rm -rf %t && split-file %s %t
// RUN: %clang_cc1 -std=c++20 -fsyntax-only -fsafe-cxx -fapinotes -fcxx-exceptions -fexceptions -isystem %t/sys -verify %t/use.cpp

//--- sys/APINotes.apinotes
Name: alib
Namespaces:
  - Name: alib
    Tags:
      - Name: task
        SafeCXXKind: owner
        ThreadAccess: movable
      - Name: event
        TrustedInterface: true
        ThreadAccess: shareable
      - Name: counter
        TrustedInterface: true
      - Name: derived_event
        TrustedInterface: true
      - Name: source_claimed
        TrustedInterface: true
      - Name: amutex
        TrustedInterface: true
        ThreadAccess: shareable
      - Name: lock_op
        SafeCXXKind: view
        ThreadAccess: movable
      - Name: lock_handle
        SafeCXXKind: view
        ThreadAccess: movable
      - Name: owned_op
        SafeCXXKind: owner
        ThreadAccess: movable
  # What safecxx-std.apinotes says of the real classes these mocks stand for.
  - Name: std
    Tags:
      - Name: vector
        SafeCXXOwns: true
        Methods:
          - Name: push_back
            SafeCXXEffect: invalidates
      - Name: shared_ptr
        SafeCXXOwns: true
      - Name: mutex
        SafeCXXOwns: true
      - Name: lock_guard
        SafeCXXKind: view
      - Name: scoped_lock
        SafeCXXKind: view

//--- sys/coroutine
#pragma clang system_header
#define _LIBCPP_VERSION 1
#pragma once
namespace std {
template <class Ret, class... Args> struct coroutine_traits {
  using promise_type = typename Ret::promise_type;
};
template <class P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
  static coroutine_handle from_address(void *) noexcept;
  void *address() const noexcept;
  void *p_ = nullptr;
};
template <class P> struct coroutine_handle {
  static coroutine_handle from_promise(P &p) noexcept;
  static coroutine_handle from_address(void *) noexcept;
  void *address() const noexcept;
  operator coroutine_handle<>() const noexcept;
  void *p_ = nullptr;
};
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
namespace std {
template <class T> struct [[gsl::Owner]] vector {
  vector();
  ~vector();
  void push_back(const T &);
};
template <class T> struct shared_ptr {
  shared_ptr();
  shared_ptr(const shared_ptr &);
  ~shared_ptr();
  T *operator->() const;
  T &operator*() const;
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
template <class M> struct scoped_lock {
  explicit scoped_lock(M &m);
  ~scoped_lock();
  M &m_;
};
} // namespace std

namespace alib {
struct task {
  struct promise_type {
    task get_return_object();
    std::suspend_always initial_suspend() noexcept;
    std::suspend_always final_suspend() noexcept;
    void return_void();
    void unhandled_exception();
  };
  task(task &&) noexcept;
  ~task();
};
void sync_wait(task &t);

struct event {
  void set();
  bool is_set() const;
  int state_ = 0;
};
// Not shareable: bump() is a plain increment.
struct counter {
  void bump();
  int n_ = 0;
};
// A base's note is not the class's: what it adds is not claimed.
struct derived_event : event {
  void bump();
  int extra_ = 0;
};
// Only notes count, not an attribute in the header itself.
struct [[clang::thread_access(shareable)]] source_claimed {
  void bump();
  int n_ = 0;
};

struct amutex;
class lock_handle {
public:
  explicit lock_handle(amutex &m) : m_(&m) {}
  lock_handle(lock_handle &&o) noexcept : m_(o.m_) { o.m_ = nullptr; }
  lock_handle &operator=(lock_handle &&o) noexcept;
  ~lock_handle();
private:
  amutex *m_;
};
class lock_op {
public:
  explicit lock_op(amutex &m) : m_(m) {}
  bool await_ready() const noexcept { return false; }
  void await_suspend(std::coroutine_handle<>) noexcept {}
  lock_handle await_resume() noexcept { return lock_handle(m_); }
private:
  amutex &m_;
};
// An awaiter that owns what it hands back a view of.
class owned_op {
public:
  owned_op();
  ~owned_op();
  bool await_ready() const noexcept { return false; }
  void await_suspend(std::coroutine_handle<>) noexcept {}
  lock_handle await_resume() noexcept;
private:
  int *state_;
};
struct amutex {
  lock_op scoped_lock() { return lock_op(*this); }
  owned_op owned_lock();
  void unlock();
  int state_ = 0;
};
} // namespace alib

//--- use.cpp
#include <lib.h>

// F2 accepted: a reference to a class the notes declare shareable.
alib::task set(alib::event &e) {
  e.set();
  co_return;
}
alib::task set_after_await(alib::event &e) {
  co_await std::suspend_always{};
  e.set();
  co_return;
}
// A shareable reference held across co_await, reached through a shared_ptr.
alib::task held_across(std::shared_ptr<alib::event> p) {
  alib::event &e = *p;
  co_await std::suspend_always{};
  e.set();
}

// The caller's borrow is still checked: the task keeps e.
alib::task outlives_event() {
  alib::event e;
  return set(e); // expected-error {{stack memory associated with local variable 'e' is returned}} expected-note {{returned here}}
}

// F2 refused. Each would let the coroutine write, at a later resume, to an
// object the caller has borrowed in the meantime.
// counter::bump is an unsynchronized write.
alib::task bump(alib::counter &c) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  c.bump();
  co_return;
}
// push_back frees the buffer a caller's reference into the vector points at.
alib::task grow(std::vector<int> &v) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  v.push_back(1);
  co_return;
}
// derived_event::bump writes extra_, which event's note does not cover.
alib::task bump_derived(alib::derived_event &e) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  e.bump();
  co_return;
}
// The attribute in the header is not a note: nothing audited the claim.
alib::task bump_claimed(alib::source_claimed &c) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  c.bump();
  co_return;
}
// A monitor (a class with a std::mutex field, each member locking first) is
// inferred shareable. Not relaxed here: no note audited it, so this one is
// refused to fail closed, not because it is a memory error.
class monitor {
public:
  void bump() { std::scoped_lock<std::mutex> g(m_); ++n_; }
private:
  std::mutex m_;
  int n_ = 0;
};
alib::task bump_monitor(monitor &m) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}}
  m.bump();
  co_return;
}
// A pointer is not a reference: it may be null or reseated.
alib::task set_ptr(alib::event *e) { // expected-error {{a coroutine parameter it can write through is not allowed in Safe C++}} expected-error {{a task parameter that is not safe to send to another thread}}
  co_return;
}

// F4 accepted: the guard borrows the mutex, which the frame keeps through
// the shared_ptr parameter.
alib::task locked(std::shared_ptr<alib::amutex> m) {
  auto lk = co_await m->scoped_lock();
  co_return;
}
// Through a reference to the shareable mutex: the task keeps the mutex
// borrowed, so the caller cannot let it go while the task lives.
alib::task locked_ref(alib::amutex &m) {
  auto lk = co_await m.scoped_lock();
  co_return;
}
alib::task mutex_dies_first() {
  alib::amutex m;
  return locked_ref(m); // expected-error {{stack memory associated with local variable 'm' is returned}} expected-note {{returned here}}
}

// F4 refused.
// The guard outlives the mutex it unlocks in its destructor.
alib::task guard_outlives_mutex(std::shared_ptr<alib::amutex> keep) {
  auto lk = co_await keep->scoped_lock(); // expected-error {{this variable's destructor may read a borrow of a variable declared after it; on every}}
  {
    alib::amutex local;
    lk = co_await local.scoped_lock(); // expected-error {{'local' does not live long enough}} expected-error {{'co_await local.scoped_lock()' is passed to be changed, and it holds a reference, view or}}
  } // expected-note {{destroyed here}}
  co_return; // expected-note {{later used by the destructor of 'lk'}}
}
// The awaiter owns what the guard points at and is gone after the co_await.
alib::task owned_awaiter(std::shared_ptr<alib::amutex> m) {
  auto lk = co_await m->owned_lock(); // expected-error {{co_await of a reference, pointer, view or iterator is not allowed in Safe C++}} expected-error {{temporary object does not live long enough}} expected-error {{this variable's destructor may read a borrow of a variable declared after it; on every}} expected-note {{destroyed here}}
  co_return; // expected-note {{later used by the destructor of 'lk'}}
}

// Safe C++ fix notes.
// expected-note@87 {{declare what it borrows before it}}
// expected-note@90 {{assign the new value where it is declared}}
// expected-note@96 {{declare what it borrows before it}}
