// expect: 'cmp' overlaps another argument the callee takes as a mutable borrow; a write through it could change or free what 'cmp' refers to [SCX0001]
#include <algorithm>
#include <ranges>
#include <vector>
void f([[clang::noescape]] const auto &g) { g(1); }
int main() {
  std::vector<int> v{3, 1, 2};
  auto cmp = [&](int a, int b) { v.push_back(a); return a < b; };
  std::sort(v.begin(), v.end(), cmp);
  return 0;
}
