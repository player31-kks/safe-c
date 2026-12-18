// expect: the destructor of 'E' can throw; a container would be left holding a destroyed element [SCX0017]
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct E {
  int t = 0;
  ~E() noexcept(false) {
    if (t != 0)
      throw 1;
  }
};
void thr(int k) {
  if (k)
    throw 1;
}
int main(int argc, char **) {
  std::vector<int> keep(40, 1);
  std::span<int> s(keep);
  try {
    std::vector<int> local(40, 2);
    E e;
    e.t = argc;
    s = local;
  } catch (int) {
    std::vector<int> f(40, 9);
    printf("%d\n", s[0]);
  }
}
