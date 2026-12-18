// expect: this call may change or free memory that a borrow still in use points into; the borrow would dangle after it [SCX0004]
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

struct S {
  std::vector<std::vector<int>> vv =
      std::vector<std::vector<int>>(2, std::vector<int>(4, 1));
  int m() {
    int &r = vv[0][0];
    for (auto &w : vv)
      w.assign(1000, 2);
    return r;
  }
};
int main() {
  S s;
  std::printf("%d\n", s.m());
}
