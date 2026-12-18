// expect: 'n' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A function-local static (not thread_local) is shared by every thread.
#include <thread>
int next() {
  static int n = 0;
  return ++n;
}
void work() {
  for (int i = 0; i < 1000; ++i)
    next();
}
int main() {
  std::jthread a(work), b(work);
  return 0;
}
