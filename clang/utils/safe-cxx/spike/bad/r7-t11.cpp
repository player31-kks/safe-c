// expect: the result of 'b.t' points into 's', which a later call may move or free before the result of 'b.t' is used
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
template <class T> struct [[gsl::Pointer]] Box {
  T t;
  Box(T x) : t(x) {}
};
int main() {
  std::string s(L);
  Box<std::string_view> b(s);
  s.assign(300, (char)120);
  std::printf("%c\n", b.t.at(0));
}
