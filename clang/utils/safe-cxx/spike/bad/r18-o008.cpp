// expect: 'counted' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cstdio>
#include <ranges>
#include <span>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  auto c = std::views::counted(v.end(), 1);
  printf("%d\n", c[0]);
}
