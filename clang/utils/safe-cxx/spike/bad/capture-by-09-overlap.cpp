// expect: the result of 'v[0]' points into 'v'
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          const std::string_view &s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int main() {
  std::vector<std::string_view> v;
  v.push_back("a");
  push(v, v[0]);
  return v[1][0];
}
