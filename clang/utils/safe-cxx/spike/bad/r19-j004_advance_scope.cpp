// expect: 'it' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <cstdio>
#include <iterator>
#include <ranges>
#include <vector>
int main() {
  std::vector<int> v(3, 1);
  auto it = v.begin();
  {
    std::vector<int> w(3, 2);
    std::ranges::advance(it, w.begin());
  }
  printf("%d\n", *it);
}
