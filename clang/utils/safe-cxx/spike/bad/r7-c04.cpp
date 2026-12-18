// expect: the constructor of the view class 'SP' is __unsafe; the constructor says what the view borrows, so it must be checked [SCX0205]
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
struct [[gsl::Pointer]] SP {
  std::string_view sv;
  __unsafe SP(std::string_view a, std::shared_ptr<std::string> p) : sv(*p) {}
  char first() const { return sv.at(0); }
};
int main() {
  auto p = std::make_shared<std::string>(L);
  SP s("k", p);
  p.reset();
  std::printf("%c\n", s.first());
}
