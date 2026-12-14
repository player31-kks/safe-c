// A lambda given straight to a standard algorithm may change what it
// captures by reference ([algorithms.requirements]: the algorithm calls it
// only before it returns and keeps no copy).
// run:
#include <algorithm>
#include <cstdio>
#include <vector>
int main() {
  std::vector<int> v{3, 1, 2}, out;
  std::ranges::for_each(v, [&](int x) { out.push_back(x); });
  std::sort(v.begin(), v.end(), [&](int a, int b) {
    out.push_back(a);
    return a < b;
  });
  std::printf("%d\n", (int)out.size());
}
