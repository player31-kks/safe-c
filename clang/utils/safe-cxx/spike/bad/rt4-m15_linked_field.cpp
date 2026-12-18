// expect: 'x_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
#include <functional>
#include <vector>
#include <utility>
class M {
  std::mutex mu_;
  int x_ = 0;
  std::shared_ptr<M> next_;
public:
  void link(std::shared_ptr<M> n) { std::scoped_lock l(mu_); next_ = std::move(n); }
  void push() { std::scoped_lock l(mu_); if (next_) next_->x_++; }
  int get() { std::scoped_lock l(mu_); return x_; }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  a->link(b);
  std::jthread t([a] { for (int i = 0; i < 1000; i++) a->push(); });
  int s = 0;
  for (int i = 0; i < 1000; i++) s += b->get();
  return s == -1;
}
