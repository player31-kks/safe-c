// expect: the destructor of 'E' can throw; a container would be left holding a destroyed element [SCX0017]
#include <cstdio>
#include <span>
#include <string>
#include <vector>
struct E {
  int t = 0;
  ~E() noexcept(false) {
    if (t != 0)
      throw 1;
  }
};
int id(const E &e) { return e.t; }
int main() {
  std::vector<int> v(40, 2);
  int &r = v[0];
  try {
    v = std::vector<int>();
    E e;
    e.t = 1;
  } catch (int) {
    std::vector<int> f(40, 9);
    printf("%d\n", r);
  }
}
