// expect: local
// make() is not a coroutine: it returns a task that borrows its own local,
// which is gone before the task runs.
#include <safe/task.hpp>
#include <vector>
safe::task<int> first(const std::vector<int> &v) { co_return v[0]; }
safe::task<int> make() {
  std::vector<int> v(40, 1);
  return first(v);
}
int main() { return safe::sync_wait(make()) == 1 ? 0 : 1; }
