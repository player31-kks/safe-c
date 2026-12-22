// expect: [SCX0033]
// A paused generator that holds a lock: another thread would unlock a mutex it never locked.
#include <memory>
#include <mutex>
#include <safe/generator.hpp>
#include <safe/join.hpp>
#include <vector>
safe::generator<int> locked(int n) {
  std::mutex mu;
  std::lock_guard lock(mu);
  co_yield n;
  co_yield n + 1;
}
int main() {
  auto g = locked(1);
  std::vector<int> other{1};
  safe::join([](safe::generator<int> &g) { auto it = g.begin(); }, g,
             [](std::vector<int> &v) { v.push_back(2); }, other);
  return 0;
}
