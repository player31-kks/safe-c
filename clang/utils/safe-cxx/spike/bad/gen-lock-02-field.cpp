// expect: [SCX0033]
// The same frame inside a class, moved to the thread by unique_ptr.
#include <memory>
#include <mutex>
#include <safe/generator.hpp>
#include <thread>
#include <utility>
safe::generator<int> locked(int n) {
  std::mutex mu;
  std::lock_guard lock(mu);
  co_yield n;
  co_yield n + 1;
}
class Holder {
  safe::generator<int> g;

public:
  Holder(int n) : g(locked(n)) {}
  void start() { auto it = g.begin(); }
};
int main() {
  auto p = std::make_unique<Holder>(1);
  p->start();
  std::jthread t([p = std::move(p)] {});
  return 0;
}
