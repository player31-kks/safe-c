// example: SCX0014
#include <string>
struct [[clang::lifetime_params(src)]] Cache {
  [[clang::lifetime(src)]] const std::string &last;
  explicit Cache(const std::string &s [[clang::lifetimebound]]) : last(s) {}
};
int main() {
  std::string s = "abc";
  Cache c(s);
  return c.last.size() == 3 ? 0 : 1;
}
