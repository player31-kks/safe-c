// expect: this argument is handed to a thread that does not own it; the thread may outlive what it points to [SCX0033]
#include <thread>
#include <cstdio>
#include <vector>
#include <memory>
#include <mutex>
const std::vector<int>& table() {
  static const std::vector<int> t(1000, 1);
  return t;
}
class Holder {
public:
  void set(std::jthread t) {
    std::scoped_lock g(m_);
    t_ = std::move(t);
  }
private:
  std::mutex m_;
  std::jthread t_;
};
int main() {
  auto h = std::make_shared<Holder>();
  table();
  h->set(std::jthread([h] {
    long s = 0;
    for (int k = 0; k < 200000; ++k)
      for (int x : table()) s += x;
    std::printf("%ld\n", s);
  }));
}
