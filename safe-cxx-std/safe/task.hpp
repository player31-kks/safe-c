// safe::task<T>: a lazily started coroutine that another task can co_await,
// and safe::sync_wait to run one to completion on the current thread.
//
//   safe::task<std::size_t> count(const std::string &text) {
//     co_return text.size();
//   }
//   safe::task<std::size_t> twice(const std::string &text) {
//     std::size_t a = co_await count(text);
//     std::size_t b = co_await count(text);
//     co_return a + b;
//   }
//   std::size_t n = safe::sync_wait(twice(text));
//
// What the borrow checker sees:
// - A coroutine's result borrows every reference, view or iterator it is
//   given, and *this for a member coroutine (the frame keeps them), so a task
//   may not outlive them, nor be awaited after they change. Awaiting a task
//   made in the same expression (co_await count(text)) is always fine.
// - task has a lifetime parameter for those borrows and is [[gsl::Owner]] of
//   its frame.
// - The only thing a task's body may co_await is another task: await_transform
//   takes nothing else. A co_await runs the awaited task to its end before the
//   awaiting one goes on; nothing else runs in between.
// - What a frame holds across a co_await (locals, parameters, the
//   temporaries of the expression) must be safe to send to another thread,
//   and no lock may be held there (checked by -fsafe-cxx, not by this header).
//
// The result is delivered by value; an exception the body throws comes out of
// the co_await (or sync_wait). A task cannot be copied or moved: a moved-to
// object would hold the frame without the borrows the checker tied to the
// first one. Awaiting or running a task twice stops the program.
//
// Needs C++20; below that the header is empty so it still builds alone with
// any compiler from C++17 up.
#pragma once
#include "config.hpp"

#if defined(__cpp_impl_coroutine) && __has_include(<coroutine>)
#include <coroutine>
#include <cstdlib>
#include <exception>
#include <optional>
#include <utility>

namespace safe {

template <class T> class task;

namespace task_detail {

// The parts of a task's promise that do not depend on T.
class promise_base {
public:
  std::suspend_always initial_suspend() const noexcept { return {}; }
  // Hands control back to whoever awaited the task (symmetric transfer, so a
  // long chain of awaits does not grow the stack), or to sync_wait.
  struct final_awaiter {
    bool await_ready() const noexcept { return false; }
    template <class P>
    std::coroutine_handle<> await_suspend(std::coroutine_handle<P> h) noexcept {
      return h.promise().continuation_;
    }
    void await_resume() const noexcept {}
  };
  final_awaiter final_suspend() const noexcept { return {}; }
  void unhandled_exception() noexcept { exception_ = std::current_exception(); }

  // A task's body may await only another task. static: the awaiter is made
  // from the awaited task alone, and a member would look to the borrow
  // checker as if it borrowed the promise.
  template <class U> static auto await_transform(task<U> &t) noexcept {
    return t.awaiter_();
  }
  template <class U> static auto await_transform(task<U> &&t) noexcept {
    return t.awaiter_();
  }
  template <class U> static void await_transform(U &&) = delete;

  std::coroutine_handle<> continuation_ = std::noop_coroutine();
  std::exception_ptr exception_;
};

template <class T> class promise_value : public promise_base {
public:
  // By value: a reference parameter of a non-const member would look to the
  // borrow checker as if the promise kept what co_return was given.
  void return_value(T v) { value_.emplace(std::move(v)); }
  T take() {
    if (!value_)
      std::abort();
    return std::move(*value_);
  }

private:
  std::optional<T> value_;
};

template <> class promise_value<void> : public promise_base {
public:
  void return_void() const noexcept {}
  void take() const noexcept {}
};

} // namespace task_detail

template <class T> class SAFE_CXX_OWNER SAFE_CXX_LIFETIME_PARAMS(a) task {
public:
  class promise_type : public task_detail::promise_value<T> {
  public:
    task get_return_object() noexcept {
      return task(std::coroutine_handle<promise_type>::from_promise(*this));
    }
  };
  using handle = std::coroutine_handle<promise_type>;

  task(const task &) = delete;
  task &operator=(const task &) = delete;
  task(task &&) = delete;
  task &operator=(task &&) = delete;
  ~task() {
    if (h_)
      h_.destroy();
  }

  // What co_await on a task suspends with: it starts the task and resumes
  // the awaiting coroutine when the task ends.
  class awaiter {
  public:
    bool await_ready() const noexcept { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> c) noexcept {
      h_.promise().continuation_ = c;
      return h_;
    }
    T await_resume() { return task::finish(h_); }

  private:
    friend class task;
    explicit awaiter(handle h) noexcept : h_(h) {}
    handle h_;
  };

private:
  template <class U> friend class task;
  friend class task_detail::promise_base;
  template <class U> friend U sync_wait(task<U> &);

  explicit task(handle h) noexcept : h_(h) {}
  // Once only: a second await would resume a finished frame.
  handle start() {
    if (!h_ || started_)
      std::abort();
    started_ = true;
    return h_;
  }
  awaiter awaiter_() { return awaiter(start()); }
  static T finish(handle h) {
    if (!h.done())
      std::abort();
    if (std::exception_ptr e = std::exchange(h.promise().exception_, nullptr))
      std::rethrow_exception(e);
    return h.promise().take();
  }

  handle h_;
  bool started_ = false;
};

// Runs the task to its end on this thread and returns its result. Every
// await in it completes before resume() returns: a task only ever waits on
// another task, which runs at once.
template <class T> T sync_wait(task<T> &t) {
  typename task<T>::handle h = t.start();
  h.resume();
  return task<T>::finish(h);
}
template <class T> T sync_wait(task<T> &&t) { return sync_wait(t); }

} // namespace safe

#endif // __cpp_impl_coroutine
