// expect: local variable 'a' does not live long enough
#include <string>
#include <string_view>
void set(std::string_view &out,
         std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out = s;
}
int main() {
  std::string_view r;
  {
    std::string a(100, 'x');
    set(r, a);
  }
  return r[0];
}
