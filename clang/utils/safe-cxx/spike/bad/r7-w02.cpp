// expect: the result of 'v.sv' points into 's', which a later call may move or free before the result of 'v.sv' is used
#include <cstdio>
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
  std::string s(L);
  V v(s);
  s.assign(300, (char)120);
  std::printf("%c\n", v.sv.at(0));
}
