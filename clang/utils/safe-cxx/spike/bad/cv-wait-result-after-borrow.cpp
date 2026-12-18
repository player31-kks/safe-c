// expect: condition variable wait after the start of the method; waiting unlocks the monitor, so a borrow taken before it could dangle [SCX0039]
// The wait's result is used, but a borrow of a field is taken before it: the
// wait unlocks, another thread may clear v_, and r dangles.
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>
class Q {
public:
  std::string first() {
    std::unique_lock l(mu_);
    const std::string &r = v_.front();
    bool ok = cv_.wait_for(l, std::chrono::milliseconds(1), [this] { return !v_.empty(); });
    return ok ? r : std::string();
  }

private:
  std::mutex mu_;
  std::condition_variable cv_;
  std::vector<std::string> v_;
};
int main() {
  Q q;
  return static_cast<int>(q.first().size());
}
