// expect: knows what each field borrows only when it is given one value per field
// Assigning a pair of an owner converts it to a view of that owner.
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
int main() { Item p(1, std::string_view()); { std::pair<int, std::string> o(1, make()); p = o; } return (int)count(p.second); }
