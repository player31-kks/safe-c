// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
// The contract ties the result to a, but the body pushes a token of b.
struct [[clang::lifetime_params(src)]] Token {
  [[clang::lifetime(src)]] std::string_view text;
  explicit Token(std::string_view t) : text(t) {}
};
[[clang::lifetimes(return = a)]]
std::vector<Token> lex(const std::string &a, const std::string &b) {
  std::vector<Token> v;
  v.push_back(Token(a));
  v.push_back(Token(b));
  return v;
}
int main() {
  std::string a = "a";
  std::vector<Token> v = lex(a, std::string("a value long enough to live on the heap"));
  std::string c(v[1].text);
  std::puts(c.c_str());
}
