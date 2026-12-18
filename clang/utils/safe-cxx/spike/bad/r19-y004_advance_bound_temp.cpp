// expect: 'it' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <cstdio>
#include <iterator>
#include <ranges>
#include <string>
std::string mk() { return std::string(40, 'm'); }
int main() {
  std::string v(40, 'a');
  auto it = v.begin();
  std::ranges::advance(it, mk().begin());
  printf("%c\n", *it);
}
