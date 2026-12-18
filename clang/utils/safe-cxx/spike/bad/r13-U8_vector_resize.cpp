// expect: field 'flag' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
#include <array>
#include <cstdio>
#include <memory>
#include <vector>
struct Pad {
  std::array<unsigned char, 200000> bytes{};
};
struct D {
  bool flag;
  Pad pad;
  D();
};
D::D() = default;
int main() {
  {
    std::vector<unsigned char> g(200100, 0xBE);
  }
  std::vector<D> v;
  v.resize(1);
  std::vector<long> a(2, 0);
  a[v[0].flag] = 1;
  printf("%ld %ld\n", a[0], a[1]);
}
