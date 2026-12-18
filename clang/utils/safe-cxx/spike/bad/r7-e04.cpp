// expect: 'buf' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
__unsafe std::string &buf() {
  static std::string s(L);
  return s;
}
int main() {
  std::string_view sv = buf();
  buf().assign(300, (char)120);
  std::printf("%c\n", sv.at(0));
}
