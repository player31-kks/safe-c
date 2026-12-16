// expect: the result of 'r.text' points into 'v', which a later call may move or free before the result of 'r.text' is used
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
// A reference into the vector is read after push_back reallocated it.
struct [[clang::lifetime_params(src)]] Token {
  [[clang::lifetime(src)]] std::string_view text;
  explicit Token(std::string_view t) : text(t) {}
};
int main() {
  std::string s = "a value long enough to live on the heap";
  std::vector<Token> v;
  v.push_back(Token(s));
  const Token &r = v[0];
  for (int i = 0; i < 100; i++)
    v.push_back(Token(s));
  std::string c(r.text);
  std::puts(c.c_str());
}
