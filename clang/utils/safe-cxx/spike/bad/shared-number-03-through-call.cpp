// expect: a writable reference to a number shared through std::shared_ptr
// run() relies on its caller: a and b don't overlap.
#include <memory>
#include <safe/join.hpp>
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
static void run(int &a, int &b) { safe::join(inc, a, inc, b); }
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  run(*p, *q);
  return *p == 0;
}
