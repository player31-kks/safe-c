// expect: field 'x' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <array>
#include <cstdio>
#include <memory>
#include <vector>
struct B {
  int x;
  B(int a) : x(a) {}
};
struct D : B {
  using B::B;
  bool flag;
  std::array<unsigned char, 200000> pad{};
};
int main() {
  {
    std::vector<unsigned char> g(200100, 0xBE);
  } // freed; a large block is reused without being cleared
  auto d = std::make_unique<D>(1); // inheriting constructor leaves 'flag' unset
  std::vector<long> a(2, 0);
  a[d->flag] = 0x4141414141414141; // bounds check assumes a bool is 0 or 1
  printf("%ld %ld\n", a[0], a[1]);
}
