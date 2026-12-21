// expect: parameter 's' does not live long enough [-Werror,-Wlifetime-safety-use-after-scope]
#include <string>
#include <string_view>
void f(std::string s, std::string_view &out) { out = s; }
int main() {
  std::string_view sv;
  f(std::string(100, 'x'), sv);
  return sv[0];
}
