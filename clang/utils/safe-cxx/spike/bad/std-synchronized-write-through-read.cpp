// expect: const_cast is not allowed
// Writing through a reader's const T&: other readers hold the lock too.
#include <safe/synchronized.hpp>
int main() {
  safe::synchronized<int> g(0);
  auto r = g.read();
  const_cast<int &>(r.get()) = 1;
  return 0;
}
