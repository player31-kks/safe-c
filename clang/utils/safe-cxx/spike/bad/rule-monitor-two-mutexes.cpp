// expect: a monitor with more than one mutex is not allowed
#include <mutex>
class counter {
  std::mutex a;
  std::mutex b;
  int n = 0;

public:
  void add() {
    std::lock_guard<std::mutex> l(a);
    n = n + 1;
  }
};
