// expect: does not live long enough
// A reference to one field of a class with two lifetimes keeps what the field borrows.
#include <string>
#include <string_view>
struct [[clang::lifetime_params(a, b)]] Two {
  [[clang::lifetime(a)]] std::string_view first;
  [[clang::lifetime(b)]] std::string_view second;
  [[clang::lifetimes(a = x, b = y)]] Two(std::string_view x, std::string_view y) : first(x), second(y) {}
};
static const std::string_view &half(const Two &p) { return p.first; }
static std::string make() { return std::string("a string long enough to be on the heap"); }
static int count(std::string_view x) { int n = 0; for (char c : x) n += c == (char)97; return n; }
int main() { std::string_view v; { std::string s = make(); Two p(s, s); v = half(p); } return count(v); }
