// expect: [SCX0218]
// The analysis of unset variables follows scalars only: a[2] read whatever was in memory.
#include <array>
int main() {
  std::array<int, 4> a;
  return a[2];
}
