// expect: is returned
// Each half has its own lifetime: the dead one is refused.
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
using Item = std::pair<int, std::string_view>;
static std::string make() { return std::string("a string long enough to be on the heap"); }
static size_t count(std::string_view x) {
  size_t n = 0;
  for (char c : x)
    n += c == (char)97;
  return n;
}
static std::string_view pick(const std::string &n) { std::string k = make(); std::pair<std::string_view, std::string_view> p(k, n); return p.first; }
int main() { std::string s = make(); return (int)count(pick(s)); }
