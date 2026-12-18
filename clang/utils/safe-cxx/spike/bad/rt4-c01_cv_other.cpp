// expect: 'cv_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
#include <functional>
#include <vector>
#include <atomic>
#include <stop_token>
#include <condition_variable>
#include <optional>
#include <utility>
class M {
  std::mutex mu_;
  std::condition_variable_any cv_;
  int x_ = 0;
public:
  void bump() { std::scoped_lock l(mu_); x_++; cv_.notify_all(); }
  int waitOther(std::shared_ptr<M> o) { std::unique_lock l(mu_); o->cv_.wait_for(l, std::chrono::microseconds(1)); x_ += o->x_; return x_; }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  std::jthread t([a, b] { for (int i = 0; i < 200; i++) a->waitOther(b); });
  for (int i = 0; i < 1000; i++) b->bump();
  return 0;
}
