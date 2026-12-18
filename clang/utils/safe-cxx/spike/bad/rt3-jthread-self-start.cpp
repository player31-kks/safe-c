// expect: monitor method parameter 'me' of type 'std::shared_ptr<Holder>' may still be reached by another thread; the method would share it across threads [SCX0210]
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
  void start(std::shared_ptr<Holder> me) {
    std::scoped_lock g(m_);
    t_ = std::jthread([me] { std::printf("%d\n", table()[0]); });
  }
private:
  std::mutex m_;
  std::jthread t_;
};
int main() {
  auto h = std::make_shared<Holder>();
  table();
  h->start(h);
  std::jthread u([] {
    long s = 0;
    for (int k = 0; k < 200000; ++k)
      for (int x : table()) s += x;
    std::printf("%ld\n", s);
  });
}
