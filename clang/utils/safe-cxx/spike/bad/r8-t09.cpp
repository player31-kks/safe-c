// expect: a base class in view class 'V'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
#define CAT(a, b) a##b
#define LB [[CAT(cla, ng)::lifetimebound]]
struct P {
  std::string s;
  P(const std::string &x) : s(x) {}
};
struct [[gsl::Pointer]] V : P {
  V(const std::string &x) : P(x) {}
  std::string_view get() const { return s; }
};
int main() {
  std::string s(L);
  std::string_view v;
  {
    V b(s);
    v = b.get();
  }
  std::printf("%c\n", v.at(0));
}
