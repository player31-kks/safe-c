// expect: field 'flags' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <array>
#include <cstdio>
#include <memory>
#include <vector>
struct Pad {
  std::array<unsigned char, 200000> bytes{};
};
struct D {
  bool flags[2];
  Pad pad;
  D() {}
};
int main() {
  {
    std::vector<unsigned char> g(200100, 0xBE);
  }
  auto d = std::make_unique<D>();
  for (bool f : d->flags) {
    std::vector<long> a(2, 0);
    a[f] = 1;
    printf("%ld %ld\n", a[0], a[1]);
  }
}
