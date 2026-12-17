// run:
// [[clang::lifetime_capture_by(out)]] is Rust's 's: 'out: out may keep
// borrows of s, callers follow them, and a two-level call works.
#include <string>
#include <string_view>
#include <vector>
void push(std::vector<std::string_view> &out,
          std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out.push_back(s);
}
void push_twice(std::vector<std::string_view> &out,
                std::string_view s [[clang::lifetime_capture_by(out)]]) {
  push(out, s);
  push(out, "literal");
}
void set(std::string_view &out,
         std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out = s;
}
void put(std::vector<std::string_view> &out,
         const std::string &s [[clang::lifetime_capture_by(out)]],
         const std::string &unrelated) {
  out.emplace_back(s);
  if (!out.empty() && !unrelated.empty())
    out[0] = s;
}
int main() {
  std::string a = "abc";
  std::vector<std::string_view> v;
  push(v, a);
  push_twice(v, a);
  {
    std::string tmp = "t";
    put(v, a, tmp);
  }
  std::string_view r;
  set(r, a);
  return v.size() == 4 && v[0] == "abc" && v[2] == "literal" && r == a ? 0 : 1;
}
