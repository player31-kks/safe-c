// expect: a writable reference to a number shared through std::shared_ptr
// p and q are one int: two threads would write it at once.
#include <memory>
#include <safe/join.hpp>
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  safe::join(inc, *p, inc, *q);
  return *p == 0;
}
