// expect: 'a' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <concepts>
#include <cstdio>
#include <string>
#include <string_view>
int main() {
  std::string keep(40, 'k');
  std::string_view a = keep;
  {
    std::string tmp(40, 't');
    std::string_view b = tmp;
    std::ranges::swap(a, b);
  }
  printf("%c\n", a[5]);
}
