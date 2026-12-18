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
public:
  M() {}
  explicit M(std::shared_ptr<M> o) : x_(o->x_) {}
  void bump() { std::scoped_lock l(mu_); x_++; }
  int get() { std::scoped_lock l(mu_); return x_; }
};
int main() {
  auto a = std::make_shared<M>();
  std::jthread t([a] { for (int i = 0; i < 1000; i++) a->bump(); });
  int s = 0;
  for (int i = 0; i < 1000; i++) { auto c = std::make_shared<M>(a); s += c->get(); }
  return s == -1;
}
