// expect: raw pointer passed to 'read'; it reads or writes through the pointer with no bounds check [SCX0029]
// A constant length is not checked against the buffer.
#include <unistd.h>
#include <array>
int main() {
  std::array<char, 4> a{};
  return (int)read(0, a.data(), 64);
}
