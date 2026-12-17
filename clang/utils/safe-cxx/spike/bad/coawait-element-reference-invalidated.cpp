// expect: which a later call may move or free
// The task borrows an element; growing the vector frees the element before
// the task runs.
#include <safe/task.hpp>
#include <vector>
safe::task<int> get(const int &x) { co_return x; }
int main() {
  std::vector<int> v{1, 2, 3};
  auto t = get(v[0]);
  for (int i = 0; i < 100; ++i)
    v.push_back(i);
  return safe::sync_wait(t);
}
