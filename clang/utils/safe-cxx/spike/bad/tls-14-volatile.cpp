// expect: 'flag' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A plain static int read and written by two threads (volatile does not make it atomic).
#include <thread>
volatile int flag = 0;
void bump() {
  for (int i = 0; i < 1000; ++i)
    flag = flag + 1;
}
int main() {
  std::jthread a(bump), b(bump);
  return 0;
}
