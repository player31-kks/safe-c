// expect: 'cdata' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cstdio>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<int> v{1, 2, 3};
  std::span<int> s = std::span<int>(v).last(0);
  int x = *std::ranges::cdata(s);
  printf("%d\n", x);
}
