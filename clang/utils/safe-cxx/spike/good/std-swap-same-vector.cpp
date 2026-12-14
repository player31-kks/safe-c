// Two elements of one vector may be swapped with std::swap or a member swap:
// [swappable.requirements] allows both arguments to name one object, and an
// exchange of two elements moves nothing the vector owns. (Issue #146 first
// kept this refused in favour of std::iter_swap; a part of an element swapped
// with its container stays refused, see safe-cxx-swap-elements.cpp.)
// run:
#include <cstdio>
#include <utility>
#include <vector>
void f(std::vector<int> &v) {
  if (v.size() >= 2)
    std::swap(v[0], v[1]);
}
int main() {
  std::vector<int> v{1, 2};
  f(v);
  std::vector<std::vector<int>> vv(2, std::vector<int>(1));
  vv[0].swap(vv[1]);
  std::swap(vv[0], vv[0]);
  std::printf("%d %d\n", v[0], (int)vv[0].size());
}
