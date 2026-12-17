// expect: local variable 'l' does not live long enough
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  std::string l(100, 'x');
  out.push_back(l);
}
int main() {
  std::vector<std::string_view> v;
  push(v, "a");
  return v[0][0];
}
