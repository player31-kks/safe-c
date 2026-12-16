// expect: the result of 'r.text' points into 't', which a later call may move or free before the result of 'r.text' is used
#include <algorithm>
#include <array>
#include <cstdio>
#include <deque>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
struct [[clang::lifetime_params(src)]] Token {
  [[clang::lifetime(src)]] std::string_view text;
  explicit Token(std::string_view t) : text(t) {}
};
static void use(std::string_view x) {
  std::string c(x);
  std::puts(c.c_str());
}
int main() {
  std::string keep = "a value long enough to live on the heap";
  Token t(keep);
  const Token &r = t;
  {
    std::string s = "a value long enough to live on the heap";
    t = Token(s);
  }
  use(r.text);
}
