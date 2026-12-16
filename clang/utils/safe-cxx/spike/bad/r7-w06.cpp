// expect: the result of 's.sp' points into 'a', which a later call may move or free before the result of 's.sp' is used
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#define L "hello world long string past sso buffer"
struct [[gsl::Pointer]] V {
  std::string_view sv;
  V(std::string_view x) : sv(x) {}
  char first() const { return sv.at(0); }
};
int main() {
  std::vector<int> a{1};
  struct [[gsl::Pointer]] S {
    std::span<int> sp;
    S(std::span<int> x) : sp(x) {}
  };
  S s(a);
  a.clear();
  a.shrink_to_fit();
  s.sp.front() = 3;
  std::printf("%d\n", 1);
}
