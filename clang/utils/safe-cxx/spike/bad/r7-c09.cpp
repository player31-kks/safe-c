// expect: 'get' is __unsafe and returns a borrow without saying from what; its body is not checked, so callers go by its declaration [SCX0023]
#include <cstdio>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
struct [[gsl::Pointer]] V {
  std::string_view sv;
  V(std::string_view x) : sv(x) {}
  char first() const { return sv.at(0); }
};
struct [[gsl::Pointer]] W {
  std::vector<int> &v;
  W(std::vector<int> &x) : v(x) {}
  void grow() const {
    for (int i = 0; i < 100; i++)
      v.push_back(i);
  }
};
struct C {
  std::vector<int> mine{1};
  __unsafe std::string_view get(const std::string &other) const {
    return other;
  }
};
int main() {
  C c;
  std::string_view sv;
  {
    std::string o(L);
    sv = c.get(o);
  }
  std::printf("%c\n", sv.at(0));
}
