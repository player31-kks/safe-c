// expect: 'it' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <cstdio>
#include <iterator>
#include <ranges>
#include <string>
#include <vector>
int main() {
  std::vector<std::string> v(3, std::string(40, 'a'));
  auto it = v.begin();
  {
    std::vector<std::string> w(3, std::string(40, 'b'));
    std::ranges::advance(it, w.begin() + 1);
  }
  printf("%s\n", it->c_str());
}
