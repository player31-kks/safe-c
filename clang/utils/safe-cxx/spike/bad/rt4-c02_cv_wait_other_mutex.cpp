// expect: 'mu_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include <atomic>
#include <utility>
#include <condition_variable>
#include <chrono>
class M {
  std::mutex mu_;
  std::condition_variable_any cv_;
  int x_ = 0;
public:
  void bump() { std::scoped_lock l(mu_); x_++; }
  void nap(std::shared_ptr<M> o) { std::unique_lock l(mu_); cv_.wait_for(o->mu_, std::chrono::microseconds(1)); }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  std::jthread t([a, b] { for (int i = 0; i < 100; i++) a->nap(b); });
  for (int i = 0; i < 1000; i++) b->bump();
  return 0;
}
