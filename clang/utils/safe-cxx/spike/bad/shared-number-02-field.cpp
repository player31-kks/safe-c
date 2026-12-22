// expect: a writable reference to a number shared through std::shared_ptr
#include <memory>
#include <safe/join.hpp>
struct Pair {
  int a = 0;
  int b = 0;
};
static void inc(int &x) {
  for (int i = 0; i < 1000; i++)
    x++;
}
int main() {
  auto p = std::make_shared<Pair>();
  auto q = p;
  safe::join(inc, p->a, inc, q->a);
  return p->a == 0;
}
