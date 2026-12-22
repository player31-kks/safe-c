// expect: std::shared_ptr
#include <memory>
#include <safe/join.hpp>
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
int main() {
  auto p = std::make_shared<int>(0);
  auto q = p;
  safe::join(inc, *p.get(), inc, *q.get());
  return *p == 0;
}
