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
struct [[gsl::Pointer]] SBox {
  Box<std::string> own;
  std::string_view sv;
  SBox() : own(L), sv(own.t) {}
};
int main() {
  SBox a;
  {
    SBox b;
    a = b;
  }
  std::printf("%c\n", a.sv.at(0));
}
