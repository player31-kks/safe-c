// expect: [SCX0224]
// example: SCX0224
#include <mutex>
#include <safe/task.hpp>
safe::task<int> load(int id) { co_return id; }
safe::task<int> total(int id) {
  std::mutex mu;
  std::lock_guard lock(mu);
  int n = co_await load(id);
  co_return n + 1;
}
