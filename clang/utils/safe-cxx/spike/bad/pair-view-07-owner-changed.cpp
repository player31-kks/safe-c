// expect: points into 's', which a later call may move or free
// The string is written while the pair borrows it.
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
int main() { std::string s = make(); Item p(1, s); s += make(); return (int)count(p.second); }
