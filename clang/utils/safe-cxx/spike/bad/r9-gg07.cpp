// expect: this returns the view object a reference parameter refers to, not what the view borrows; callers keep only the borrowed data alive [SCX0006]
#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>
#ifndef __SAFE_CXX__
#define __unsafe
#endif
#define L "hello world long string past sso buffer"
#define CAT(a, b) a##b
#define LB [[CAT(cla, ng)::lifetimebound]]
struct [[gsl::Pointer]] SR {
  const std::string &s;
  SR(const std::string &a) : s(a) {}
  std::string_view get() const { return s; }
};
std::string_view f(const SR &x LB) { return x.get(); }
int main() {
  std::string str(L);
  SR x(str);
  std::string_view s = f(x);
  str += L;
  str += L;
  std::printf("%c\n", s.at(0));
}
