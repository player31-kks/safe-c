// expect: a field of class type in view class 'Box'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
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
  Box<std::string> b(L);
  Box<std::string_view> v(b.t);
  {
    Box<std::string> c(L);
    v = Box<std::string_view>(c.t);
  }
  std::printf("%c\n", v.t.at(0));
}
