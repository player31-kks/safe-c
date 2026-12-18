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
void pause(std::condition_variable_any& cv, std::mutex& m) { cv.wait_for(m, std::chrono::microseconds(50)); }
class M {
  std::mutex mu_;
  std::condition_variable_any cv_;
  std::vector<int> v_ = std::vector<int>(4);
public:
  void a() { std::scoped_lock l(mu_); auto it = v_.begin(); pause(cv_, mu_); *it = 1; }
  void b() { std::scoped_lock l(mu_); v_ = std::vector<int>(4); }
};
int main() {
  auto p = std::make_shared<M>();
  std::jthread t([p] { for (int i = 0; i < 2000; i++) p->a(); });
  for (int i = 0; i < 200000; i++) p->b();
}