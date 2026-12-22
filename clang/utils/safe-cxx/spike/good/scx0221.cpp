// example: SCX0221
#include <safe/synchronized.hpp>
class Counter {
  safe::synchronized<int> value{0};

public:
  void set(int next) {
    *value.write() = next;
  }
};
