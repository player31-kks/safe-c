// expect: a writable reference to a number shared through std::shared_ptr
// ++*p and *q = 1 are the number again.
#include <memory>
#include <safe/join.hpp>
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  safe::join(inc, ++*p, inc, *q = 1);
  return *p == 0;
}
