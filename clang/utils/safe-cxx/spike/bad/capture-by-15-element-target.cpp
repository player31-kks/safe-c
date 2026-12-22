// expect: must be given a variable by name
#include <string>
#include <string_view>
#include <vector>
static void set(std::string_view &out,
                std::string_view s [[clang::lifetime_capture_by(out)]]) {
  out = s;
}
int main() {
  std::vector<std::string_view> v(1);
  {
    std::string s = std::string("a string long enough to be on the heap");
    set(v[0], s);
  }
  size_t n = 0;
  for (std::string_view x : v)
    for (char c : x)
      n += c == 'a';
  return (int)n;
}
