// expect: parameter 'out' lets the function re-point the caller's reference, pointer, view or iterator; it could point it at something that dies first [SCX0022]
#include <string>
#include <string_view>
void set(std::string_view &out, std::string_view in) { out = in; }
int main() {
  std::string_view sv = "l";
  {
    std::string a(100, 'x');
    set(sv, a);
  }
  return sv[0];
}
