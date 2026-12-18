// expect: 'counted' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cstdio>
#include <ranges>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  auto s = std::views::counted(v.begin(), 100);
  printf("%d\n", s[50]);
}
