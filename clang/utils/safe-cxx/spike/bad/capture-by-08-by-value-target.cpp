// expect: a [[clang::lifetime_capture_by]] target that is a parameter taken by value
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
int main() {
  std::vector<std::string_view> v;
  push(v, "a");
  return (int)v.size();
}
