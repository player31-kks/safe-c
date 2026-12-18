// expect: 'it' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <cstdio>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
int main() {
  std::string v(40, 'a');
  std::string_view sv = v;
  auto it = sv.begin();
  {
    std::string w(40, 'b');
    std::string_view ws = w;
    std::ranges::advance(it, ws.begin() + 1);
  }
  printf("%c\n", *it);
}
