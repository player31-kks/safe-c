// safe::generator<T>: a lazy sequence written as a coroutine (C++23's
// std::generator, which the Apple SDK's libc++ lacks).
//
//   safe::generator<std::string> lines(const std::string &text) {
//     std::string line;
//     for (char c : text) {
//       if (c == '\n') { co_yield line; line.clear(); }
//       else line += c;
//     }
//   }
//   for (const std::string &l : lines(text)) use(l);
//
// What the borrow checker sees:
// - A coroutine's result borrows every reference, view or iterator it is
//   given, and *this for a member coroutine (the frame keeps them), so the
//   generator may not outlive them, nor be used after they change.
// - generator has a lifetime parameter for those borrows and is
//   [[gsl::Owner]] of its frame: an iterator from begin() borrows it.
// - iterator is [[gsl::Owner]] too: the reference *it gives borrows the
//   iterator, and ++it (a non-const call) ends it, since the frame moves on to
//   the next value. The yielded reference points into the frame, which lives
//   on the heap until the generator is destroyed.
// - Only this header names std::coroutine_handle; checked code may not.
//
// Needs C++20. Neither a generator nor its iterator can be copied or moved: a
// moved-to object would hold the frame without the borrows the checker tied
// to the first one. Calling begin() twice, or * or ++ past the end, stops the
// program. The body may not co_await.
#pragma once
#include "config.hpp"

// Coroutines need C++20; below that the header is empty so it still builds
// alone with any compiler from C++17 up.
#if defined(__cpp_impl_coroutine) && __has_include(<coroutine>)
#include <coroutine>
#include <cstdlib>
#include <exception>
#include <memory>
#include <utility>

namespace safe {

template <class T> class SAFE_CXX_OWNER SAFE_CXX_LIFETIME_PARAMS(a) generator {
public:
  class promise_type;
  using handle = std::coroutine_handle<promise_type>;

  class promise_type {
  public:
    generator get_return_object() noexcept {
      return generator(handle::from_promise(*this));
    }
    std::suspend_always initial_suspend() const noexcept { return {}; }
    std::suspend_always final_suspend() const noexcept { return {}; }
    // The yielded object stays alive while the coroutine is suspended at
    // this co_yield: it is a frame local, or a temporary of the co_yield
    // expression, which ends only after the coroutine resumes.
    std::suspend_always yield_value(const T &v) noexcept {
      value_ = std::addressof(v);
      return {};
    }
    void return_void() const noexcept {}
    void unhandled_exception() { exception_ = std::current_exception(); }
    // A generator's body may not await anything: nothing would resume it.
    template <class U> void await_transform(U &&) = delete;

  private:
    friend class generator;
    const T *value_ = nullptr;
    std::exception_ptr exception_;
  };

  struct sentinel {};

  class SAFE_CXX_OWNER SAFE_CXX_LIFETIME_PARAMS(a) iterator {
  public:
    iterator(const iterator &) = delete;
    iterator &operator=(const iterator &) = delete;
    iterator(iterator &&) = delete;
    iterator &operator=(iterator &&) = delete;

    const T &operator*() const SAFE_CXX_LIFETIMEBOUND {
      if (!h_ || h_.done())
        std::abort();
      return *h_.promise().value_;
    }
    iterator &operator++() SAFE_CXX_LIFETIMEBOUND {
      if (!h_ || h_.done())
        std::abort();
      generator::step(h_);
      return *this;
    }
    bool operator==(sentinel) const noexcept { return !h_ || h_.done(); }
    bool operator!=(sentinel s) const noexcept { return !(*this == s); }

  private:
    friend class generator;
    explicit iterator(handle h) noexcept : h_(h) {}
    handle h_;
  };

  generator(const generator &) = delete;
  generator &operator=(const generator &) = delete;
  generator(generator &&) = delete;
  generator &operator=(generator &&) = delete;
  ~generator() {
    if (h_)
      h_.destroy();
  }

  // Runs the body to its first co_yield. Only once: a second begin() would
  // hand out a second iterator over the same frame.
  iterator begin() SAFE_CXX_LIFETIMEBOUND {
    if (!h_ || started_)
      std::abort();
    started_ = true;
    step(h_);
    return iterator(h_);
  }
  sentinel end() const noexcept { return {}; }

private:
  explicit generator(handle h) noexcept : h_(h) {}
  static void step(handle h) {
    h.resume();
    if (std::exception_ptr e = std::exchange(h.promise().exception_, nullptr))
      std::rethrow_exception(e);
  }
  handle h_;
  bool started_ = false;
};

} // namespace safe

#endif // __cpp_impl_coroutine
