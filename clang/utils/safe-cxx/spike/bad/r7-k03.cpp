// expect: 'f' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
struct [[gsl::Pointer]] W {
  std::vector<int> &v;
  W(std::vector<int> &x) : v(x) {}
  void fill(const int &x) const { v.assign(100, x); }
};
__unsafe std::string_view f(const std::string &a, std::string_view b) {
  return a;
}
int main() {
  std::string_view keep(L);
  std::string_view sv;
  {
    std::string a(L);
    sv = f(a, keep);
  }
  std::printf("%c\n", sv.at(0));
}
