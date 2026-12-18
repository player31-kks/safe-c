// expect: 'v_' is a monitor field of another object; that object's lock is not held here [SCX0038]
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include <optional>
#include <atomic>
#include <utility>
class M {
  std::mutex mu_;
  std::vector<int> v_;
public:
  void push(int x) { std::scoped_lock l(mu_); v_.push_back(x); }
  int sumOther(std::shared_ptr<M> o) { std::scoped_lock l(mu_); int s = 0; for (int x : o->v_) s += x; return s; }
};
int main() {
  auto a = std::make_shared<M>();
  auto b = std::make_shared<M>();
  std::jthread t([a, b] { int s = 0; for (int i = 0; i < 1000; i++) s += a->sumOther(b); return s; });
  for (int i = 0; i < 10000; i++) b->push(i);
  return 0;
}
