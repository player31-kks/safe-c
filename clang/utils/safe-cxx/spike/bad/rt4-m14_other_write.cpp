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
public:
  int get() { std::scoped_lock l(mu_); return x_; }
  void give(std::shared_ptr<M> o) { std::scoped_lock l(mu_); o->x_ = x_ + 1; }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  std::jthread t([a, b] { for (int i = 0; i < 1000; i++) a->give(b); });
  int s = 0;
  for (int i = 0; i < 1000; i++) s += b->get();
  return s == -1;
}
