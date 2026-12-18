// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
__unsafe void f(std::vector<int> &src, std::vector<int>::iterator &out) {
  out = src.begin();
}
int main() {
  std::vector<int> v{1}, o{2};
  auto it = o.begin();
  f(v, it);
  for (int i = 0; i < 100; i++)
    v.push_back(i);
  std::printf("%d\n", *it);
}
