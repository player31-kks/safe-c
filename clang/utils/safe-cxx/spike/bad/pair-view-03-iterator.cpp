// expect: does not live long enough
// A pair in a vector, read through an iterator.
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
int main() { std::vector<Item> r; { std::string s = make(); r.push_back(Item(1, s)); } auto it = r.begin(); return (int)count(it->second); }
