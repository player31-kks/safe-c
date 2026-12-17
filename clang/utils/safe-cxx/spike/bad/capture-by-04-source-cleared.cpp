// expect: 'v' points into 'a'
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int main() {
  std::string a(100, 'x');
  std::vector<std::string_view> v;
  push(v, a);
  a.clear();
  a.shrink_to_fit();
  return v[0][0];
}
