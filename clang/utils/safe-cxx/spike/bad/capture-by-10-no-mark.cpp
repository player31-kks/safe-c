// expect: or mark the parameters it stores with [[clang::lifetime_capture_by(out)]]
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out, std::string_view s) {
  out.push_back(s);
}
int main() {
  std::vector<std::string_view> v;
  {
    std::string a(100, 'x');
    push(v, a);
  }
  return v[0][0];
}
