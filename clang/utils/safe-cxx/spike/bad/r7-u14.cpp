// expect: 'f' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
__unsafe std::span<int> f(std::span<int> s, std::vector<int> &w) {
  return std::span<int>(w);
}
int main() {
  std::vector<int> v{1}, w{2};
  std::span<int> s = f(v, w);
  for (int i = 0; i < 100; i++)
    w.push_back(i);
  std::printf("%d\n", s.front());
}
