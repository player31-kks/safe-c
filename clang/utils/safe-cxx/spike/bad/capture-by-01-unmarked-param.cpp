// expect: storing in a [[clang::lifetime_capture_by]] target a borrow of something other than a parameter that names it
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]],
          std::string_view u) {
  out.push_back(u);
}
int main() {
  std::vector<std::string_view> v;
  {
    std::string t(100, 'x');
    push(v, "keep", t);
  }
  return v[0][0];
}
