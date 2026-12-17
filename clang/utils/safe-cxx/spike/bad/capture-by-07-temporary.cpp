// expect: temporary object does not live long enough
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int main() {
  std::vector<std::string_view> v;
  push(v, std::string(100, 't'));
  return v[0][0];
}
