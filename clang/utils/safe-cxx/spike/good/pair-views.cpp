// run: a pair of a number and a view is one borrowed value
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
static Item parse(std::string_view s [[clang::lifetimebound]]) { return Item(7, s.substr(0, 3)); }
static std::optional<Item> find(const std::vector<Item> &items [[clang::lifetimebound]], int key) {
  for (const Item &i : items)
    if (i.first == key)
      return i;
  return std::nullopt;
}
int main() {
  std::string s = "abc=1, bcd=2";
  Item p = parse(s);
  if (p.first != 7 || p.second != "abc")
    return 1;
  std::vector<Item> items;
  items.push_back(p);
  items.push_back(Item(8, std::string_view(s).substr(7)));
  std::optional<Item> f = find(items, 8);
  if (!f || f->second != "bcd=2")
    return 2;
  std::string_view v = items[0].second;
  return count(v) == 1 ? 0 : 3;
}
