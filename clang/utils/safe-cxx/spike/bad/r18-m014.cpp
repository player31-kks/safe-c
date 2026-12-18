// expect: 'counted' is not on the Safe C++ library list; the checker does not know what it keeps, changes or frees [SCX0028]
#include <cstdio>
#include <ranges>
#include <string>
int main() {
  std::string s = "abc";
  auto c = std::views::counted(s.begin(), 64);
  printf("%c\n", c[40]);
}
