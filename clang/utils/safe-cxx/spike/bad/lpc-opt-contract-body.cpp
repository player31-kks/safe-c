// expect: this returns a borrow the function's [[clang::lifetimes]] does not bind to the result; callers would not keep what it points into alive [SCX0009]
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
// The contract says the result borrows a, but the body returns a token of b.
struct [[clang::lifetime_params(src)]] Token {
  [[clang::lifetime(src)]] std::string_view text;
  explicit Token(std::string_view t) : text(t) {}
};
[[clang::lifetimes(return = a)]]
std::optional<Token> first(const std::string &a, const std::string &b) {
  if (a.empty())
    return std::nullopt;
  return Token(b);
}
int main() {
  std::string a = "a";
  std::optional<Token> o = first(a, std::string("a value long enough to live on the heap"));
  std::string c(o->text);
  std::puts(c.c_str());
}
