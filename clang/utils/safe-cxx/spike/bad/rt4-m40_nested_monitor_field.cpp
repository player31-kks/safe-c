// expect: 'x_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include <utility>
class In {
  std::mutex mu_;
  int x_ = 0;
public:
  void bump() { std::scoped_lock l(mu_); x_++; }
  int pull(std::shared_ptr<In> o) { std::scoped_lock l(mu_); x_ += o->x_; return x_; }
};
class Out {
  std::mutex mu_;
  std::shared_ptr<In> in_ = std::make_shared<In>();
public:
  std::shared_ptr<In> inner() { std::scoped_lock l(mu_); return in_; }
  void tick() { std::scoped_lock l(mu_); in_->bump(); }
};
int main() {
  auto o = std::make_shared<Out>();
  auto mine = std::make_shared<In>();
  std::jthread t([o] { for (int i = 0; i < 1000; i++) o->tick(); });
  auto shared = o->inner();
  for (int i = 0; i < 1000; i++) mine->pull(shared);
  return 0;
}
