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
  std::unique_ptr<int> u_ = std::make_unique<int>(0);
public:
  void a() { std::scoped_lock l(mu_); int& r = *u_; cv_.wait_for(mu_, std::chrono::microseconds(50)); r++; }
  void b() { std::scoped_lock l(mu_); u_ = std::make_unique<int>(0); }
};
int main() {
  auto p = std::make_shared<M>();
  std::jthread t([p] { for (int i = 0; i < 2000; i++) p->a(); });
  for (int i = 0; i < 200000; i++) p->b();
}