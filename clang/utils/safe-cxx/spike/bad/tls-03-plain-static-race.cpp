// expect: 'counter' is a mutable global or static; any function could change it while a caller holds a borrow into it [SCX0024]
// A plain mutable static written by two threads races.
#include <thread>
static int counter = 0;
void bump() {
  for (int i = 0; i < 1000; ++i)
    counter = counter + 1;
}
int main() {
  std::jthread a(bump), b(bump);
  return 0;
}
