// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
#include <string>
#include <string_view>
void f(std::string_view &out, const std::string &s) { out = s; }
int main() {
  std::string_view sv;
  f(sv, std::string(100, 'x'));
  return sv[0];
}
