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
template <class T>
class M {
  std::mutex mu_;
  T x_{};
public:
  void bump() { std::scoped_lock l(mu_); x_++; }
  T steal(std::shared_ptr<M> o) { std::scoped_lock l(mu_); x_ += o->x_; return x_; }
};
int main() {
  auto a = std::make_shared<M<long>>();
  auto b = std::make_shared<M<long>>();
  std::jthread t([a, b] { for (int i = 0; i < 1000; i++) a->steal(b); });
  for (int i = 0; i < 1000; i++) b->bump();
  return 0;
}
