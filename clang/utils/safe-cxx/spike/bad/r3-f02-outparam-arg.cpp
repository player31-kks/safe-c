// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
#include <string>
#include <string_view>
void f(std::string_view &out, const std::string &s) { out = s; }
int main() {
  std::string_view sv;
  std::string a(100, 'x');
  f(sv, a);
  a = "y";
  a.shrink_to_fit();
  return sv[0];
}
