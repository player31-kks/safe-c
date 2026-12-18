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
__unsafe std::string_view f(std::string_view a, const std::string &b) {
  return b;
}
int main() {
  std::string keep("hello world long string past sso");
  std::string_view sv;
  {
    std::string b("other long string past the sso buffer");
    sv = f(keep, b);
  }
  std::printf("%c\n", sv.at(0));
}
