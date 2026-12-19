// expect: a field of class type in view class 'X'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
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
#include <array>
struct [[gsl::Pointer]] X {
  std::string_view sv;
  std::array<int, 4> buf;
  X(std::string_view a) : sv(a), buf{1, 2, 3, 4} {}
  std::span<const int> b() const { return buf; }
};
int main() {
  std::string s(L);
  std::span<const int> r;
  {
    X x(s);
    r = x.b();
  }
  std::printf("%d\n", r[0]);
}
