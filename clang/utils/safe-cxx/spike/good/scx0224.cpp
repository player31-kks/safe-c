// example: SCX0224
#include <mutex>
#include <safe/task.hpp>
safe::task<int> load(int id) { co_return id; }
safe::task<int> total(int id) {
  int n = co_await load(id);
  std::mutex mu;
  std::lock_guard lock(mu);
  co_return n + 1;
}
