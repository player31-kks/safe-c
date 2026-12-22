// expect: a writable reference to a number shared through std::shared_ptr
#include <memory>
#include <safe/join.hpp>
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  int &a = *p;
  int &b = *q;
  safe::join(inc, a, inc, b);
  return a == 0;
}
