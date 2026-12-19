// expect: a span or iterator over views as a field in view class 'Toks'; a view class is copied freely, so it holds only borrows and plain values and doesn't run code of its own [SCX0019]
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
struct [[clang::lifetime_params(src)]] Toks {
  [[clang::lifetime(src)]] std::span<const Token> toks;
};
Toks wrap(const std::vector<Token> &v) { return Toks{v}; }
int main() {
  std::string keep = "a value long enough to live on the heap";
  std::vector<Token> w;
  w.push_back(Token(keep));
  Toks t = wrap(w);
  {
    std::vector<Token> v;
    v.push_back(Token(keep));
    t = wrap(v);
  }
  use(t.toks[0].text);
}
