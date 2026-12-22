// expect: knows what each field borrows only when it is given one value per field
// A pair of an owner converts to a pair of a view of it.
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
static std::pair<int, std::string> owner() { return {1, make()}; }
int main() { Item p = owner(); return (int)count(p.second); }
