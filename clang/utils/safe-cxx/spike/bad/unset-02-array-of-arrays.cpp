// expect: [SCX0218]
#include <array>
int main() {
  std::array<std::array<int, 2>, 2> a;
  a[0][0] = 1;
  return a[1][1];
}
