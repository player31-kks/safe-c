// expect: condition variable wait after the start of the method; waiting unlocks the monitor, so a borrow taken before it could dangle [SCX0039]
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include <atomic>
#include <utility>
#include <condition_variable>
#include <string>
#include <string_view>
class M {
  std::mutex mu_;
  std::condition_variable_any cv_;
  std::vector<int> v_ = std::vector<int>(4);
  std::string s_ = "short";
  int n_ = 0;
  int started_ = 0;
public:
  int reader() {
    std::scoped_lock l(mu_);
    auto it = v_.begin();
    started_ = 1;
    while (n_ == 0) cv_.wait_for(mu_, std::chrono::milliseconds(1));
    *it = 7;
    return 0;
  }
  int started() { std::scoped_lock l(mu_); return started_; }
  void writer() {
    std::scoped_lock l(mu_);
    for (int i = 0; i < 1000; i++) v_.push_back(i);
    s_ = std::string(1000, 'x');
    n_ = 1;
    cv_.notify_all();
  }
};
int main() {
  auto p = std::make_shared<M>();
  std::jthread t([p] { p->reader(); });
  while (!p->started()) {}
  p->writer();
}