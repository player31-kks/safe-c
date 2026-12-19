// expect: 'vv[0][0]' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'vv[0][0]' refers to [SCX0001]
#include <span>
#include <vector>
int f(std::span<std::vector<int>> s, const int &x) {
  s[0].clear();
  s[0].shrink_to_fit();
  return x;
}
int main() {
  std::vector<std::vector<int>> vv{{1, 2, 3}};
  return f(vv, vv[0][0]);
}
