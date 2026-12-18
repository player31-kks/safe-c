// expect: 'x_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
class M {
  std::mutex mu_;
  int x_ = 0;
public:
  void bump() { std::scoped_lock l(mu_); x_++; }
  void steal(std::shared_ptr<M> o) { std::scoped_lock l(mu_); x_ += o->x_; }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  std::jthread t([a, b] { for (int i = 0; i < 1000; i++) a->steal(b); });
  for (int i = 0; i < 1000; i++) b->bump();
  return 0;
}
