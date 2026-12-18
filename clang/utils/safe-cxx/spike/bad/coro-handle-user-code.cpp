// expect: 'std::coroutine_handle' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
// A handle in checked code can destroy a frame twice; only the trusted
// safe/generator.hpp names it.
#include <coroutine>
struct Task {
  struct promise_type {
    Task get_return_object() {
      return Task{std::coroutine_handle<promise_type>::from_promise(*this)};
    }
    std::suspend_always initial_suspend() { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    void return_void() {}
    void unhandled_exception() {}
  };
  std::coroutine_handle<promise_type> h;
};
Task t() { co_return; }
int main() {
  Task a = t();
  a.h.destroy();
  a.h.resume();
  return 0;
}
