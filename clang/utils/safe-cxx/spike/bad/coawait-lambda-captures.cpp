// expect: a coroutine lambda with captures
// The frame keeps a pointer to the closure, which is a temporary gone before
// the task runs.
#include <safe/task.hpp>
#include <string>
int main() {
  std::string s(40, 'x');
  auto t = [s]() -> safe::task<std::size_t> { co_return s.size(); }();
  return safe::sync_wait(t) == 40 ? 0 : 1;
}
