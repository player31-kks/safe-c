// expect: 'a' is passed to be changed, and it holds a reference, view or iterator; the callee could re-point it at something that dies first [SCX0034]
#include <concepts>
#include <cstdio>
#include <utility>
#include <vector>
int main() {
  std::vector<int> v(3, 1);
  auto a = v.begin();
  {
    std::vector<int> w(3, 2);
    auto b = w.begin();
    std::ranges::swap(a, b);
  }
  printf("%d\n", *a);
}
