// expect: 'x_' is a monitor field of another object; that object's lock is not held here [SCX0038]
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
  int x_ = 0;
  std::shared_ptr<M> next_;
public:
  ~M() { if (next_) next_->x_ = 0; }
  void link(std::shared_ptr<M> n) { std::scoped_lock l(mu_); next_ = std::move(n); }
  void bump() { std::scoped_lock l(mu_); x_++; }
};
int main() {
  auto b = std::make_shared<M>();
  std::jthread t([b] { for (int i = 0; i < 1000; i++) b->bump(); });
  for (int i = 0; i < 200; i++) { auto a = std::make_shared<M>(); a->link(b); }
  return 0;
}
