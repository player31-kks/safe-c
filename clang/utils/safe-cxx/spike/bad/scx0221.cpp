// expect: [SCX0221]
// example: SCX0221
#include <mutex>
#include <shared_mutex>
class Counter {
  std::shared_mutex mu;
  int value = 0;

public:
  void set(int next) {
    std::shared_lock lock(mu);
    value = next;
  }
};
