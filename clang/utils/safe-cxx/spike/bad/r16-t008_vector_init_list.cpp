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
  size_t n = (size_t)-1 / (size_t)argc;
  try {
    v = std::vector<int>();
    std::vector<std::vector<int>> w{std::vector<int>(n)};
  } catch (int) {
    std::vector<int> f(40, 9);
    printf("%d\n", r);
  } catch (const std::exception &x) {
    std::vector<int> f(40, 9);
    printf("%d\n", r);
  }
}
