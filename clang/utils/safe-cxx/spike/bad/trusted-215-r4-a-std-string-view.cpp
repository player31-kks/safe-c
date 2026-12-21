// expect: local variable 's' does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
// Probe: same shape with std::string_view elements, no trusted class.
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>
int main() {
  std::vector<std::string_view> v(1);
  { std::string s(40, 'a'); std::for_each(v.begin(), v.end(), [&](std::string_view& e) { e = s; }); }
  return v[0].empty() ? 0 : v[0][0] - 'a';
}
