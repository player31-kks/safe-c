// expect: local variable 'a' does not live long enough
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int main() {
  std::vector<std::string_view> longer;
  {
    std::string a(100, 'x');
    std::vector<std::string_view> v;
    push(v, a);
    push(longer, v[0]);
  }
  return longer[0][0];
}
