// expect: 'pool' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
__unsafe std::vector<int> &pool() {
  static std::vector<int> p{1};
  return p;
}
int main() {
  std::vector<int> &a = pool();
  std::vector<int> &b = pool();
  int &r = a.front();
  for (int i = 0; i < 100; i++)
    b.push_back(i);
  std::printf("%d\n", r);
}
