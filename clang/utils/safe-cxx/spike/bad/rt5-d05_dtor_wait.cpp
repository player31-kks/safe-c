// expect: condition variable wait after the start of the method; waiting unlocks the monitor, so a borrow taken before it could dangle [SCX0039]
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include <map>
#include <atomic>
#include <utility>
#include <condition_variable>
#include <string>
class M {
  std::mutex mu_;
  std::condition_variable_any cv_;
  int x_ = 0;
public:
  ~M() { cv_.wait_for(mu_, std::chrono::microseconds(1)); }
  void b() { std::scoped_lock l(mu_); x_++; }
};
int main() {
  auto p = std::make_shared<M>();
  p->b();
}