// expect: field 'n' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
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
struct [[gsl::Pointer]] X {
  std::string_view sv;
  int n;
  X(std::string_view a) : sv(a), n(3) {}
  const int &num() const { return n; }
};
const int &get(const std::string &s) {
  X x(s);
  return x.num();
}
int main() {
  std::string s(L);
  std::printf("%d\n", get(s));
}
