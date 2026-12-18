// expect: raw pointer passed to 'read'; it reads or writes through the pointer with no bounds check [SCX0029]
// data() of one buffer with size() of another.
#include <unistd.h>
#include <string>
int main() {
  std::string small(2, ' '), big(100, ' ');
  return (int)read(0, small.data(), big.size());
}
