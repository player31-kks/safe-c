// expect: 'counted' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cstdio>
#include <ranges>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  int t = 0;
  for (int x : std::views::counted(v.begin() + 1, 3))
    t += x;
  printf("%d\n", t);
}
