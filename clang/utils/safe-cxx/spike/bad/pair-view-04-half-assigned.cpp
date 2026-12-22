// expect: changing what a view class borrows is not allowed
// Writing one half would lose what the pair borrows.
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
int main() { Item p(1, std::string_view()); { std::string s = make(); p.second = s; } return (int)count(p.second); }
