// expect: a field of class type in view class 'SV'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#define L "hello world long string past sso buffer"
struct [[gsl::Pointer]] SV {
  std::string own;
  std::string_view sv;
  SV() : own(L), sv(own) {}
  char first() const { return sv.at(0); }
};
SV mk() {
  SV a;
  SV b = a;
  return b;
}
int main() {
  SV s = mk();
  std::printf("%c\n", s.first());
}
