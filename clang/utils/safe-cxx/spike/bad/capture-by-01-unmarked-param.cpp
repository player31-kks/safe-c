// expect: this re-points the caller's view, reference or iterator at a borrow of something the signature does not name; callers would not keep it alive [SCX0013]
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
