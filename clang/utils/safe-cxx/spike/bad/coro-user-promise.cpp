// expect: a coroutine whose promise type is not from a trusted header
// get_return_object hands out a reference to the promise; the coroutine runs
// to the end at once and frees its frame, promise included.
#include <coroutine>
#include <string>
struct Task {
  struct promise_type {
    std::string name = std::string(40, 'p');
    Task get_return_object() { return Task{*this}; }
    std::suspend_never initial_suspend() { return {}; }
    std::suspend_never final_suspend() noexcept { return {}; }
    void return_void() {}
    void unhandled_exception() {}
  };
  promise_type &p;
};
Task t() { co_return; }
int main() {
  Task a = t();
  return a.p.name[0] == 'p' ? 0 : 1;
}
