// expect: 'peek' is a static method in a monitor
#include <mutex>
class counter {
  std::mutex m;
  int n = 0;

public:
  static int peek(const counter &c) { return c.n; }
  void add() {
    std::lock_guard<std::mutex> l(m);
    n = n + 1;
  }
};
