// expect: 'b' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <concepts>
#include <cstdio>
#include <string>
#include <string_view>
std::string_view pick(const std::string &s) { return s; }
int main() {
  std::string keep(40, 'k');
  std::string_view a = keep;
  {
    std::string tmp(40, 't');
    std::string_view b = pick(tmp);
    std::ranges::swap(b, a);
  }
  printf("%c\n", a[5]);
}
