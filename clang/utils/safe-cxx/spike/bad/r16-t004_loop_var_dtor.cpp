// expect: the destructor of 'E' can throw; a container would be left holding a destroyed element [SCX0017]
#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
struct E {
  int t = 0;
  E() = default;
  E(int a) : t(a) {}
  ~E() noexcept(false) {
    if (t != 0)
      throw 1;
  }
};
struct W {
  E e;
  int z = 0;
};
struct Grab {
  std::vector<int> mine;
  Grab(std::vector<int> &src, int k) : mine(std::move(src)) {
    if (k)
      throw 1;
  }
};
int main(int argc, char **) {
  std::vector<int> v(40, 2);
  int &r = v[0];
  try {
    for (int i = 0; i < 2; i++) {
      E e(i * argc);
      if (i == 1)
        v = std::vector<int>();
    }
  } catch (int) {
    std::vector<int> f(40, 9);
    printf("%d\n", r);
  } catch (const std::exception &x) {
    std::vector<int> f(40, 9);
    printf("%d\n", r);
  }
}
